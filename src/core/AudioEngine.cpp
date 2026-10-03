#include "Lyric/core/AudioEngine.hpp"
#include "Lyric/core/AudioDecoder.hpp"
#include "Lyric/core/CrossfadeTiming.hpp"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <memory>
#include <optional>
#include <vector>

namespace lyric::core {

namespace {

constexpr std::size_t kTrackBufferCapacity = 48000 * 8 * 2; // ~8s stereo @ 48kHz of decode-ahead

/// One track's decode-in-progress state: its own buffer (raw, pre-DSP
/// samples), its own decode thread, and the format info FFmpeg reported.
/// Lives entirely inside this .cpp - AudioEngine's header doesn't need to
/// know this exists, since it's only ever used as a local variable inside
/// runEngineThread().
struct TrackSlot {
    explicit TrackSlot(std::size_t bufferCapacity) : buffer(bufferCapacity) {}

    RingBuffer<float> buffer;
    AudioDecoder::StreamInfo info;
    std::thread thread;
    std::atomic<bool> finished{false};
    std::atomic<bool> failed{false};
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

} // namespace

AudioEngine::AudioEngine() : outputBuffer_(kOutputBufferCapacity) {}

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

    if (!output_.start(outputBuffer_, static_cast<int>(sampleRate_), channelCount_)) {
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
    output_.stop();
    running_ = false;
}

bool AudioEngine::isRunning() const {
    return running_;
}

void AudioEngine::setCrossfadeDuration(double seconds) {
    crossfadeDurationSeconds_ = seconds;
}

void AudioEngine::setEqBandGain(int bandIndex, double gainDb) {
    eq_.setBandGain(bandIndex, gainDb);
}

void AudioEngine::setBs2bPreset(BS2B::Preset preset) {
    bs2b_.prepare(sampleRate_, preset); // re-preparing resets filter state - acceptable for a preset change
}

void AudioEngine::runEngineThread() {
    auto popNextPath = [this]() -> std::optional<std::string> {
        std::lock_guard<std::mutex> lock(queueMutex_);
        if (queue_.empty()) {
            return std::nullopt;
        }
        std::string path = queue_.front();
        queue_.pop_front();
        return path;
    };

    auto startSlot = [this](const std::string& path) {
        auto slot = std::make_unique<TrackSlot>(kTrackBufferCapacity);
        TrackSlot* rawSlot = slot.get();

        rawSlot->thread = std::thread([this, rawSlot, path]() {
            auto onSamples = [this, rawSlot](const float* samples, int sampleCount) {
                const int total = sampleCount * rawSlot->info.channelCount;
                for (int i = 0; i < total; ++i) {
                    while (!rawSlot->buffer.push(samples[i]) && !stopRequested_) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    }
                }
            };

            AudioDecoder decoder;
            bool ok = decoder.decode(path, rawSlot->info, onSamples,
                                      [this]() { return !stopRequested_.load(); });
            rawSlot->failed = !ok;
            rawSlot->finished = true;
        });

        return slot;
    };

    auto firstPath = popNextPath();
    if (!firstPath) {
        running_ = false;
        return;
    }
    std::unique_ptr<TrackSlot> current = startSlot(*firstPath);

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
            continue;
        }

        const long totalFrames =
            static_cast<long>(current->info.durationSeconds * current->info.sampleRate + 0.5);
        const long crossfadeFrames =
            static_cast<long>(crossfadeDurationSeconds_ * current->info.sampleRate + 0.5);

        std::unique_ptr<TrackSlot> next;
        bool crossfadeStarted = false;
        long framesPlayed = 0;

        std::vector<float> outgoingFrame(static_cast<std::size_t>(channelCount_));
        std::vector<float> incomingFrame(static_cast<std::size_t>(channelCount_));
        std::vector<float> blended(static_cast<std::size_t>(channelCount_));

        while (!stopRequested_) {
            if (!popFrame(current->buffer, outgoingFrame.data(), channelCount_)) {
                if (current->finished) {
                    break; // genuinely out of samples - this track is done
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }

            ++framesPlayed;
            const long framesRemaining = totalFrames - framesPlayed;

            if (!crossfadeStarted && isInCrossfadeWindow(framesRemaining, crossfadeFrames)) {
                auto nextPath = popNextPath();
                if (nextPath) {
                    next = startSlot(*nextPath);
                    crossfader_.start(static_cast<int>(crossfadeFrames > 0 ? crossfadeFrames : 1));
                }
                crossfadeStarted = true; // don't re-check every frame even if queue was empty
            }

            const float* finalFrame = outgoingFrame.data();

            if (next && crossfader_.isActive()) {
                bool gotIncoming = popFrameOrFinished(next->buffer, incomingFrame.data(), channelCount_,
                                                       stopRequested_, next->finished);
                if (!gotIncoming) {
                    std::fill(incomingFrame.begin(), incomingFrame.end(), 0.0f);
                }
                crossfader_.processFrame(outgoingFrame.data(), incomingFrame.data(), blended.data(), channelCount_);
                finalFrame = blended.data();
            }

            std::vector<float> processed(finalFrame, finalFrame + channelCount_);
            eq_.process(processed.data(), 1);
            if (channelCount_ == 2) {
                bs2b_.process(processed.data(), 1);
            }

            pushFrameBlocking(outputBuffer_, processed.data(), channelCount_, stopRequested_);
        }

        if (current->thread.joinable()) {
            current->thread.join();
        }

        if (next) {
            current = std::move(next); // crossfade handoff - next becomes current, already decoding
        } else {
            auto nextPath = popNextPath();
            current = nextPath ? startSlot(*nextPath) : nullptr;
        }
    }

    if (current && current->thread.joinable()) {
        current->thread.join();
    }

    running_ = false;
}

} // namespace lyric::core
