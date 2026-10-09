#include "Lyric/core/AudioEngine.hpp"

#include "Lyric/core/AudioDecoder.hpp"
#include "Lyric/core/AudioOutput.hpp"
#include "Lyric/core/TrackAnalysisCache.hpp"

#include <algorithm>
#include <chrono>
#include <climits>
#include <cmath>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <vector>

namespace lyric::core {

namespace {

constexpr std::size_t kTrackBufferCapacity = 48000 * 8 * 2; // ~8s stereo @ 48kHz of decode-ahead

/// Sends audio to the real sound device.
class DeviceSink final : public IAudioSink {
public:
    bool start(RingBuffer<float>& source, int sampleRate, int channelCount) override {
        return output_.start(source, sampleRate, channelCount);
    }
    void stop() override { output_.stop(); }

private:
    AudioOutput output_;
};

/// One track's decode-in-progress state: its own buffer (raw, pre-DSP
/// samples), its own decode thread, and the format info FFmpeg reported.
/// Lives entirely inside this .cpp - AudioEngine's header doesn't need to
/// know this exists.
struct TrackSlot {
    TrackSlot(std::string trackPath, std::size_t bufferCapacity)
        : path(std::move(trackPath)), buffer(bufferCapacity) {}

    std::string path;
    RingBuffer<float> buffer;
    AudioDecoder::StreamInfo info;
    std::thread thread;
    std::atomic<bool> finished{false};
    std::atomic<bool> failed{false};

    /// Set to make the decode thread stop early (used when a fade finishes
    /// before the track's own end).
    std::atomic<bool> cancelled{false};
};

/// Pops exactly one frame (channelCount samples) off `buffer`. Returns
/// false immediately (without partially consuming the frame) if the
/// first sample isn't available yet.
bool popFrame(RingBuffer<float>& buffer, float* outFrame, int channelCount) {
    for (int ch = 0; ch < channelCount; ++ch) {
        if (!buffer.pop(outFrame[ch])) {
            return false;
        }
    }
    return true;
}

/// Like popFrame, but waits (briefly, repeatedly) for samples to appear -
/// UNLESS the producer thread has already finished AND the buffer is
/// genuinely empty, in which case it gives up and returns false (treated
/// by the caller as "nothing more is coming").
bool popFrameOrFinished(RingBuffer<float>& buffer, float* outFrame, int channelCount,
                        const std::atomic<bool>& stopRequested, const std::atomic<bool>& producerFinished) {
    for (int ch = 0; ch < channelCount; ++ch) {
        while (!buffer.pop(outFrame[ch])) {
            if (stopRequested.load() || (producerFinished.load() && buffer.empty())) {
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    return true;
}

void pushFrameBlocking(RingBuffer<float>& buffer, const float* frame, int channelCount,
                       const std::atomic<bool>& stopRequested) {
    for (int ch = 0; ch < channelCount; ++ch) {
        while (!buffer.push(frame[ch]) && !stopRequested) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
}

std::string describeSeconds(double seconds) {
    std::ostringstream text;
    text.setf(std::ios::fixed);
    text.precision(2);
    text << seconds << " s";
    return text.str();
}

} // namespace

AudioEngine::AudioEngine() : outputBuffer_(kOutputBufferCapacity), sink_(std::make_unique<DeviceSink>()) {}

AudioEngine::AudioEngine(std::unique_ptr<IAudioSink> sink)
    : outputBuffer_(kOutputBufferCapacity), sink_(std::move(sink)) {}

AudioEngine::~AudioEngine() {
    stop();
}

bool AudioEngine::prepare(double sampleRate, int channelCount) {
    if (running_) {
        return false; // don't reconfigure while playing
    }

    sampleRate_ = sampleRate;
    channelCount_ = channelCount;

    eq_.prepare(sampleRate_, channelCount_);
    if (channelCount_ == 2) {
        bs2b_.prepare(sampleRate_);
    }

    prepared_ = true;
    return true;
}

void AudioEngine::enqueue(const std::string& path) {
    std::lock_guard<std::mutex> lock(queueMutex_);
    queue_.push_back(path);
}

void AudioEngine::clearQueue() {
    std::lock_guard<std::mutex> lock(queueMutex_);
    queue_.clear();
}

bool AudioEngine::start() {
    if (!prepared_ || running_) {
        return false;
    }

    if (!sink_->start(outputBuffer_, static_cast<int>(sampleRate_), channelCount_)) {
        return false;
    }

    stopRequested_ = false;
    running_ = true;
    engineThread_ = std::thread(&AudioEngine::runEngineThread, this);
    return true;
}

void AudioEngine::stop() {
    stopRequested_ = true;
    if (engineThread_.joinable()) {
        engineThread_.join();
    }
    sink_->stop();
    running_ = false;
}

bool AudioEngine::isRunning() const {
    return running_;
}

void AudioEngine::setCrossfadeDuration(double seconds) {
    std::lock_guard<std::mutex> lock(settingsMutex_);
    crossfadeDurationSeconds_ = seconds;
}

void AudioEngine::setTransitionMode(TransitionMode mode) {
    std::lock_guard<std::mutex> lock(settingsMutex_);
    transitionMode_ = mode;
}

void AudioEngine::setTransitionOptions(const TransitionOptions& options) {
    std::lock_guard<std::mutex> lock(settingsMutex_);
    transitionOptions_ = options;
}

void AudioEngine::setTransitionLogger(std::function<void(const std::string&)> logger) {
    std::lock_guard<std::mutex> lock(settingsMutex_);
    transitionLogger_ = std::move(logger);
}

void AudioEngine::setAnalysisCache(std::shared_ptr<TrackAnalysisCache> cache) {
    std::lock_guard<std::mutex> lock(settingsMutex_);
    sharedAnalysisCache_ = std::move(cache);
}

void AudioEngine::setFirstTrackStartOffset(double seconds) {
    std::lock_guard<std::mutex> lock(settingsMutex_);
    firstTrackStartOffsetSeconds_ = std::max(0.0, seconds);
}

void AudioEngine::setEqBandGain(int bandIndex, double gainDb) {
    eq_.setBandGain(bandIndex, gainDb);
}

void AudioEngine::setBs2bPreset(BS2B::Preset preset) {
    bs2b_.prepare(sampleRate_, preset); // re-preparing resets filter state - acceptable for a preset change
}

void AudioEngine::runEngineThread() {
    playQueue();  // everything it owns (decode threads, analysis cache) is gone when this returns
    running_ = false;
}

void AudioEngine::playQueue() {
    // A consistent copy of the settings, taken at the start of each track so
    // that a change made from another thread applies cleanly to the NEXT
    // track instead of half-way through one.
    struct Settings {
        TransitionMode mode;
        TransitionOptions options;       // preferredCrossfadeSeconds already filled in
        double crossfadeSeconds;
        std::function<void(const std::string&)> logger;
        double firstTrackStartOffsetSeconds;
    };
    auto takeSettings = [this]() {
        std::lock_guard<std::mutex> lock(settingsMutex_);
        Settings s{transitionMode_, transitionOptions_, crossfadeDurationSeconds_, transitionLogger_,
                   firstTrackStartOffsetSeconds_};
        s.options.preferredCrossfadeSeconds = s.crossfadeSeconds;
        return s;
    };

    auto popNextPath = [this]() -> std::optional<std::string> {
        std::lock_guard<std::mutex> lock(queueMutex_);
        if (queue_.empty()) {
            return std::nullopt;
        }
        std::string path = queue_.front();
        queue_.pop_front();
        return path;
    };
    auto peekNextPath = [this]() -> std::optional<std::string> {
        std::lock_guard<std::mutex> lock(queueMutex_);
        if (queue_.empty()) {
            return std::nullopt;
        }
        return queue_.front();
    };

    auto startSlot = [this](const std::string& path) {
        auto slot = std::make_unique<TrackSlot>(path, kTrackBufferCapacity);
        TrackSlot* rawSlot = slot.get();

        rawSlot->thread = std::thread([this, rawSlot, path]() {
            auto onSamples = [this, rawSlot](const float* samples, int sampleCount) {
                const int total = sampleCount * rawSlot->info.channelCount;
                for (int i = 0; i < total; ++i) {
                    while (!rawSlot->buffer.push(samples[i]) && !stopRequested_ && !rawSlot->cancelled) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    }
                }
            };

            AudioDecoder decoder;
            bool ok = decoder.decode(path, rawSlot->info, onSamples,
                                     [this, rawSlot]() { return !stopRequested_.load() && !rawSlot->cancelled.load(); });
            rawSlot->failed = !ok;
            rawSlot->finished = true;
        });

        return slot;
    };

    // Background analysis of upcoming tracks (only used in Smart mode). Either
    // the caller's shared cache, or a private one that is destroyed - cancelling
    // any unfinished work - when playQueue() returns.
    std::shared_ptr<TrackAnalysisCache> analysisOwner;
    {
        std::lock_guard<std::mutex> lock(settingsMutex_);
        analysisOwner = sharedAnalysisCache_;
    }
    if (!analysisOwner) {
        analysisOwner = std::make_shared<TrackAnalysisCache>();
    }
    TrackAnalysisCache& analysis = *analysisOwner;
    const auto shouldAbort = [this]() { return stopRequested_.load(); };

    const auto firstPath = popNextPath();
    if (!firstPath) {
        return;
    }
    std::unique_ptr<TrackSlot> current = startSlot(*firstPath);

    // What we know about the track now playing. `timelineOffsetFrames` is how
    // far into the track playback began: 0 for a track that starts from its
    // beginning, but a track entered through a crossfade has ALREADY played
    // its first stretch inside the fade, so everything that compares against
    // the track's own timeline must add that offset.
    long timelineOffsetFrames = 0;
    bool analysisResolved = false;
    std::optional<TrackAnalysis> currentAnalysis;
    double currentGain = 1.0;
    bool isFirstTrack = true;

    while (!stopRequested_ && current) {
        // Wait until we know this track's format (or it fails outright).
        while (!stopRequested_ && current->info.sampleRate == 0 && !current->finished) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }

        if (stopRequested_) {
            break;
        }

        if (current->failed || current->info.sampleRate == 0) {
            if (current->thread.joinable()) {
                current->thread.join();
            }
            std::cerr << "AudioEngine: failed to decode a queued track, skipping\n";
            auto nextPath = popNextPath();
            current = nextPath ? startSlot(*nextPath) : nullptr;
            timelineOffsetFrames = 0;
            analysisResolved = false;
            continue;
        }

        const Settings settings = takeSettings();
        const bool smart = settings.mode == TransitionMode::Smart;
        auto log = [&settings](const std::string& message) {
            if (settings.logger) {
                settings.logger(message);
            }
        };

        // --- Loudness/tempo knowledge for the track that is starting now ---
        if (!analysisResolved) {
            currentAnalysis.reset();
            currentGain = 1.0;
            if (smart) {
                analysis.request(current->path);
                if (analysis.state(current->path) == TrackAnalysisCache::State::Pending) {
                    log("Analysing " + current->path + " ...");
                }
                analysis.waitFor(current->path, std::chrono::seconds(30), shouldAbort);
                currentAnalysis = analysis.get(current->path);
                if (currentAnalysis) {
                    currentGain = dbToLinear(trackGainDb(*currentAnalysis, settings.options));
                } else {
                    log("No analysis for " + current->path + " - playing it as-is.");
                }
            }
            analysisResolved = true;
        }
        if (stopRequested_) {
            break;
        }

        const double sampleRate = static_cast<double>(current->info.sampleRate);

        // Development aid: begin the very first track part-way in.
        if (isFirstTrack && settings.firstTrackStartOffsetSeconds > 0.0) {
            const long skip = std::lround(settings.firstTrackStartOffsetSeconds * sampleRate);
            std::vector<float> discard(static_cast<std::size_t>(channelCount_));
            for (long i = 0; i < skip && !stopRequested_; ++i) {
                if (!popFrameOrFinished(current->buffer, discard.data(), channelCount_, stopRequested_,
                                        current->finished)) {
                    break;
                }
            }
            timelineOffsetFrames = skip;
        }
        isFirstTrack = false;

        // Start analysing the next track right away so its plan is ready in time.
        if (smart) {
            if (const auto upcoming = peekNextPath()) {
                analysis.request(*upcoming);
            }
        }

        const long totalFrames = std::lround(current->info.durationSeconds * sampleRate);
        const long simpleFadeFrames = std::lround(settings.crossfadeSeconds * sampleRate);

        std::unique_ptr<TrackSlot> next;
        std::optional<TrackAnalysis> nextAnalysis;
        double nextGain = 1.0;
        bool triggered = false;
        bool fadeCompleted = false;
        long framesPlayed = 0;
        long fadeFrames = 0;
        long skipFrames = 0;

        // The Smart plan for the boundary after this track, once computable.
        bool planned = false;
        bool planGivenUp = false;
        std::string plannedPath;
        long plannedTriggerFrame = 0;
        long plannedFadeFrames = 0;
        long plannedSkipFrames = 0;

        std::vector<float> outgoingFrame(static_cast<std::size_t>(channelCount_));
        std::vector<float> incomingFrame(static_cast<std::size_t>(channelCount_));
        std::vector<float> blended(static_cast<std::size_t>(channelCount_));
        std::vector<float> processed(static_cast<std::size_t>(channelCount_));

        auto tryPlan = [&](long timelinePosition) {
            if (!currentAnalysis) {
                planGivenUp = true;
                return;
            }
            const auto upcoming = peekNextPath();
            if (!upcoming) {
                return;  // nothing queued (yet) - try again later
            }
            analysis.request(*upcoming);
            if (analysis.state(*upcoming) == TrackAnalysisCache::State::Pending) {
                // Normally the analysis finishes minutes before it is needed. But once
                // playback is within reach of the EARLIEST moment any plan could start a
                // fade (the longest allowed fade plus a beat or two of rounding), the
                // plan can't be put off any longer: wait a little for it rather than
                // lose the beat-matched transition.
                const long planDeadline =
                    totalFrames - std::lround((settings.options.maxCrossfadeSeconds + 2.0) * sampleRate);
                if (timelinePosition < planDeadline) {
                    return;  // plenty of time - try again later
                }
                analysis.waitFor(*upcoming, std::chrono::seconds(3), shouldAbort);
                if (analysis.state(*upcoming) == TrackAnalysisCache::State::Pending) {
                    planGivenUp = true;
                    log("Analysis of " + *upcoming + " is taking too long - using a plain crossfade.");
                    return;
                }
            }
            const auto upcomingAnalysis = analysis.get(*upcoming);
            if (!upcomingAnalysis) {
                planGivenUp = true;
                log("No analysis for " + *upcoming + " - using a plain crossfade.");
                return;
            }

            const TransitionPlan plan = planTransition(*currentAnalysis, *upcomingAnalysis, settings.options);
            const long trigger = std::lround(plan.crossfadeStartSeconds * sampleRate);
            if (trigger < timelinePosition) {
                planGivenUp = true;  // analysis finished too late to use
                log("Transition plan was ready too late - using a plain crossfade.");
                return;
            }

            planned = true;
            plannedPath = *upcoming;
            plannedTriggerFrame = trigger;
            plannedFadeFrames = std::lround(plan.crossfadeSeconds * sampleRate);
            plannedSkipFrames = std::lround(plan.incomingStartSeconds * sampleRate);
            log("Plan: " + plan.summary + " Fade " + describeSeconds(plan.crossfadeSeconds) + " from " +
                describeSeconds(plan.crossfadeStartSeconds) + ", entering next track at " +
                describeSeconds(plan.incomingStartSeconds) + ".");
        };

        while (!stopRequested_) {
            if (!popFrame(current->buffer, outgoingFrame.data(), channelCount_)) {
                if (current->finished) {
                    break; // genuinely out of samples - this track is done
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }

            ++framesPlayed;
            const long timelinePosition = timelineOffsetFrames + framesPlayed;

            if (currentGain != 1.0) {
                for (float& sample : outgoingFrame) {
                    sample = static_cast<float>(sample * currentGain);
                }
            }

            if (smart && !triggered && !planned && !planGivenUp && (framesPlayed & 2047) == 1) {
                tryPlan(timelinePosition);
            }

            if (!triggered) {
                // Without a plan: fade so that it ends exactly with the track.
                // (A track of unknown length is never faded, just played out.)
                const long triggerFrame =
                    planned ? plannedTriggerFrame : (totalFrames > 0 ? totalFrames - simpleFadeFrames : LONG_MAX);

                if (timelinePosition >= triggerFrame) {
                    triggered = true;

                    if (const auto nextPath = popNextPath()) {
                        next = startSlot(*nextPath);

                        const bool usePlan = planned && plannedPath == *nextPath;
                        if (smart) {
                            if (planned && !usePlan) {
                                log("The queue changed - using a plain crossfade.");
                            }
                            analysis.request(*nextPath);
                            analysis.waitFor(*nextPath, std::chrono::seconds(2), shouldAbort);
                            nextAnalysis = analysis.get(*nextPath);
                            nextGain = nextAnalysis ? dbToLinear(trackGainDb(*nextAnalysis, settings.options)) : 1.0;
                        }

                        fadeFrames = std::max(1L, usePlan ? plannedFadeFrames : simpleFadeFrames);
                        skipFrames = usePlan ? plannedSkipFrames : 0;
                        crossfader_.start(static_cast<int>(fadeFrames));

                        if (!usePlan) {
                            log("Crossfade (equal power) of " + describeSeconds(static_cast<double>(fadeFrames) / sampleRate) +
                                " into " + *nextPath);
                        }

                        // Enter the incoming track on its first beat: discard its lead-in.
                        for (long i = 0; i < skipFrames && !stopRequested_; ++i) {
                            if (!popFrameOrFinished(next->buffer, incomingFrame.data(), channelCount_,
                                                    stopRequested_, next->finished)) {
                                break;
                            }
                        }
                    }
                }
            }

            const float* finalFrame = outgoingFrame.data();

            if (next && crossfader_.isActive()) {
                bool gotIncoming = popFrameOrFinished(next->buffer, incomingFrame.data(), channelCount_,
                                                      stopRequested_, next->finished);
                if (!gotIncoming) {
                    std::fill(incomingFrame.begin(), incomingFrame.end(), 0.0f);
                } else if (nextGain != 1.0) {
                    for (float& sample : incomingFrame) {
                        sample = static_cast<float>(sample * nextGain);
                    }
                }
                crossfader_.processFrame(outgoingFrame.data(), incomingFrame.data(), blended.data(), channelCount_);
                finalFrame = blended.data();
            }

            std::copy(finalFrame, finalFrame + channelCount_, processed.begin());
            eq_.process(processed.data(), 1);
            if (channelCount_ == 2) {
                bs2b_.process(processed.data(), 1);
            }
            // Safety net: a boost, an EQ gain or two loud tracks summing in a
            // fade must never exceed full scale.
            for (float& sample : processed) {
                sample = std::clamp(sample, -1.0f, 1.0f);
            }

            pushFrameBlocking(outputBuffer_, processed.data(), channelCount_, stopRequested_);

            // The fade is complete: the outgoing track is no longer needed
            // even if it has audio left (a beat-aligned fade can end early).
            if (next && !crossfader_.isActive()) {
                fadeCompleted = true;
                break;
            }
        }

        if (fadeCompleted) {
            current->cancelled = true;  // stop decoding the rest of the outgoing track
        }
        if (current->thread.joinable()) {
            current->thread.join();
        }

        if (next) {
            // Crossfade handoff - `next` becomes current, already decoding and
            // already `skipFrames + (the fade it just played)` frames in.
            const long fadePlayed = std::max(0L, fadeFrames - static_cast<long>(crossfader_.remainingSamples()));
            current = std::move(next);
            timelineOffsetFrames = skipFrames + fadePlayed;
            currentAnalysis = nextAnalysis;
            currentGain = nextGain;
            analysisResolved = true;
        } else {
            auto nextPath = popNextPath();
            current = nextPath ? startSlot(*nextPath) : nullptr;
            timelineOffsetFrames = 0;
            analysisResolved = false;
        }
    }

    if (current && current->thread.joinable()) {
        current->cancelled = true;
        current->thread.join();
    }
}

} // namespace lyric::core
