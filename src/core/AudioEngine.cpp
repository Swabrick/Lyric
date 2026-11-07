#include "Lyric/core/AudioEngine.hpp"
#include "Lyric/core/FramePop.hpp"
#include "Lyric/core/VariableSpeedReader.hpp"

#include "Lyric/core/PluginLoader.hpp"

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

/// An incoming song is entered this far in or further: the decoder seeks there instead of reading and
/// discarding everything before it.
constexpr double kSeekEntrySeconds = 3.0;

/// Sends audio to the real sound device.
class DeviceSink final : public IAudioSink {
public:
    bool start(RingBuffer<float>& source, int sampleRate, int channelCount) override {
        return output_.start(source, sampleRate, channelCount);
    }
    void stop() override { output_.stop(); }
    void setPaused(bool paused) override { output_.setPaused(paused); }
    void setVolume(float linearGain) override { output_.setVolume(linearGain); }
    void discardBuffered() override { output_.discardBuffered(); }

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

std::string describeSeconds(double seconds) {
    std::ostringstream text;
    text.setf(std::ios::fixed);
    text.precision(2);
    text << seconds << " s";
    return text.str();
}

} // namespace

AudioEngine::AudioEngine()
    : outputBuffer_(kOutputBufferCapacity), sink_(std::make_unique<DeviceSink>()), history_(kHistoryFrames, 0.0f) {}

AudioEngine::AudioEngine(std::unique_ptr<IAudioSink> sink)
    : outputBuffer_(kOutputBufferCapacity), sink_(std::move(sink)), history_(kHistoryFrames, 0.0f) {}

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

bool AudioEngine::removeQueued(std::size_t index) {
    std::lock_guard<std::mutex> lock(queueMutex_);
    if (index >= queue_.size()) {
        return false;
    }
    queue_.erase(queue_.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

bool AudioEngine::moveQueued(std::size_t from, std::size_t to) {
    std::lock_guard<std::mutex> lock(queueMutex_);
    if (from >= queue_.size() || to >= queue_.size()) {
        return false;
    }
    if (from == to) {
        return true;
    }
    std::string moved = std::move(queue_[from]);
    queue_.erase(queue_.begin() + static_cast<std::ptrdiff_t>(from));
    queue_.insert(queue_.begin() + static_cast<std::ptrdiff_t>(to), std::move(moved));
    return true;
}

void AudioEngine::insertQueued(std::size_t index, const std::string& path) {
    std::lock_guard<std::mutex> lock(queueMutex_);
    index = std::min(index, queue_.size());
    queue_.insert(queue_.begin() + static_cast<std::ptrdiff_t>(index), path);
}

bool AudioEngine::start() {
    if (!prepared_ || running_) {
        return false;
    }

    // A previous run may have left unplayed audio behind (stop() doesn't wait
    // for the buffer to drain). The sink is stopped, so we are the only
    // thread touching the buffer: drop it so it doesn't play before the new track.
    for (float discarded = 0.0f; outputBuffer_.pop(discarded);) {
    }
    {
        std::lock_guard<std::mutex> lock(markersMutex_);
        markers_.clear();
    }
    seekPending_ = false;
    skipPending_ = false;

    if (!sink_->start(outputBuffer_, static_cast<int>(sampleRate_), channelCount_)) {
        return false;
    }
    paused_ = false;
    sink_->setPaused(false);
    sink_->setVolume(volume_.load());

    stopRequested_ = false;
    started_ = true;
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
    started_ = false;
}

bool AudioEngine::isRunning() const {
    return running_;
}

void AudioEngine::pause() {
    paused_ = true;
    sink_->setPaused(true);
}

void AudioEngine::resume() {
    paused_ = false;
    sink_->setPaused(false);
}

bool AudioEngine::isPaused() const {
    return paused_;
}

void AudioEngine::setVolume(float linearGain) {
    const float clamped = std::clamp(linearGain, 0.0f, 1.0f);
    volume_ = clamped;
    sink_->setVolume(clamped);
}

float AudioEngine::volume() const {
    return volume_;
}

bool AudioEngine::seek(double seconds) {
    if (!running_) {
        return false;
    }
    seekTargetSeconds_ = std::max(0.0, seconds);
    seekPending_ = true;
    return true;
}

bool AudioEngine::skipToNext() {
    if (!running_) {
        return false;
    }
    resume();  // "next" while paused starts the next track playing
    skipPending_ = true;
    return true;
}

bool AudioEngine::playOrder(const std::vector<std::string>& order) {
    resume();
    if (running_) {
        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            pendingOrder_ = order;
        }
        skipPending_ = true;
        return true;
    }
    stop();  // joins a finished engine thread and closes the device
    if (order.empty()) {
        return true;
    }
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        queue_.assign(order.begin(), order.end());
    }
    return start();
}

bool AudioEngine::playNow(const std::string& path) {
    resume();
    if (running_) {
        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            playNowPath_ = path;
        }
        skipPending_ = true;
        return true;
    }
    stop();  // joins a finished engine thread and closes the device
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        queue_.push_front(path);
    }
    return start();
}

std::vector<std::string> AudioEngine::queuedPaths() const {
    std::lock_guard<std::mutex> lock(queueMutex_);
    return {queue_.begin(), queue_.end()};
}

std::uint64_t AudioEngine::consumedFrames() const {
    // The consumer's own running total, as ONE atomic read. (Not "pushed minus
    // what is still buffered": that reads two counters at different instants,
    // so while the engine is pushing it can briefly go backwards.)
    return outputBuffer_.totalPopped() / static_cast<std::uint64_t>(std::max(1, channelCount_));
}

std::vector<std::string> AudioEngine::upcomingPaths() const {
    std::vector<std::string> result;

    const std::uint64_t consumed = consumedFrames();
    {
        // Markers after the audible one are tracks mixed in ahead of the speakers.
        std::lock_guard<std::mutex> lock(markersMutex_);
        std::size_t audibleIndex = markers_.size();
        for (std::size_t i = 0; i < markers_.size(); ++i) {
            if (markers_[i].outputFrame <= consumed) {
                audibleIndex = i;
            }
        }
        const std::uint64_t audibleSerial = audibleIndex < markers_.size() ? markers_[audibleIndex].serial : 0;
        const std::size_t first = audibleIndex < markers_.size() ? audibleIndex + 1 : 0;
        for (std::size_t i = first; i < markers_.size(); ++i) {
            if (markers_[i].serial != audibleSerial) {
                result.push_back(markers_[i].path);
            }
        }
    }
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        // In flight = popped from the queue but not yet registered as a marker.
        // (If it WAS just registered, the marker loop above already listed it.)
        const bool alreadyListed = !result.empty() && result.back() == inFlightPath_;
        if (inFlightPath_ && !alreadyListed) {
            result.push_back(*inFlightPath_);
        }
        result.insert(result.end(), queue_.begin(), queue_.end());
    }
    return result;
}

void AudioEngine::addMarker(std::uint64_t outputFrame, const std::string& path, double sampleRate,
                            double durationSeconds, long trackFrameAtStart, bool newTrack) {
    {
        std::lock_guard<std::mutex> lock(markersMutex_);
        TrackMarker marker;
        marker.outputFrame = outputFrame;
        marker.path = path;
        marker.sampleRate = sampleRate;
        marker.durationSeconds = durationSeconds;
        marker.trackFrameAtStart = trackFrameAtStart;
        if (newTrack || markers_.empty()) {
            marker.serial = ++serialCounter_;
        } else {
            marker.serial = markers_.back().serial;  // a seek: same track, new position
        }
        markers_.push_back(std::move(marker));
    }
    // The track is now visible through its marker; it is no longer "in flight".
    // (Separate lock, taken after releasing the first: the two are never nested.)
    std::lock_guard<std::mutex> lock(queueMutex_);
    if (inFlightPath_ && *inFlightPath_ == path) {
        inFlightPath_.reset();
    }
}

TransportSnapshot AudioEngine::snapshot() const {
    TransportSnapshot snap;
    snap.volume = volume_;

    const std::uint64_t bufferedNow = outputBuffer_.size() / static_cast<std::size_t>(std::max(1, channelCount_));

    {
        std::lock_guard<std::mutex> lock(markersMutex_);
        if (flushing_) {
            snap.trackPath = lastView_.trackPath;
            snap.trackSerial = lastView_.trackSerial;
            snap.durationSeconds = lastView_.durationSeconds;
            snap.positionSeconds = lastView_.positionSeconds;
        } else {
            const std::uint64_t consumed = consumedFrames();

            // The audible marker is the last one that has started; anything
            // before it is history and can go.
            while (markers_.size() >= 2 && markers_[1].outputFrame <= consumed) {
                markers_.pop_front();
            }
            if (!markers_.empty() && markers_.front().outputFrame <= consumed) {
                const TrackMarker& m = markers_.front();
                snap.trackPath = m.path;
                snap.trackSerial = m.serial;
                snap.durationSeconds = m.durationSeconds;
                const double frames =
                    static_cast<double>(m.trackFrameAtStart) + static_cast<double>(consumed - m.outputFrame);
                snap.positionSeconds = m.sampleRate > 0.0 ? frames / m.sampleRate : 0.0;
                if (snap.durationSeconds > 0.0) {
                    snap.positionSeconds = std::min(snap.positionSeconds, snap.durationSeconds);
                }
            }
            lastView_.trackPath = snap.trackPath;
            lastView_.trackSerial = snap.trackSerial;
            lastView_.durationSeconds = snap.durationSeconds;
            lastView_.positionSeconds = snap.positionSeconds;
        }
    }

    if (!started_) {
        snap.state = TransportSnapshot::State::Idle;
    } else if (paused_) {
        snap.state = TransportSnapshot::State::Paused;
    } else if (!running_ && bufferedNow == 0) {
        snap.state = TransportSnapshot::State::Finished;
    } else {
        snap.state = TransportSnapshot::State::Playing;
    }
    return snap;
}

std::size_t AudioEngine::copyRecentAudio(float* mono, std::size_t frames) const {
    const std::uint64_t consumed = consumedFrames();

    const std::size_t real = static_cast<std::size_t>(std::min<std::uint64_t>(frames, consumed));
    const std::size_t padding = frames - real;
    std::fill(mono, mono + padding, 0.0f);
    const std::uint64_t first = consumed - real;
    for (std::size_t i = 0; i < real; ++i) {
        mono[padding + i] = history_[static_cast<std::size_t>((first + i) & (kHistoryFrames - 1))];
    }
    return real;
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

void AudioEngine::setSkipRegistry(std::shared_ptr<SkipRegistry> registry) {
    std::lock_guard<std::mutex> lock(settingsMutex_);
    skipRegistry_ = std::move(registry);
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
    if (bandIndex < 0 || bandIndex >= Equalizer::kBandCount) {
        return;
    }
    eqTargetDb_[static_cast<std::size_t>(bandIndex)].store(gainDb, std::memory_order_relaxed);
    eqDirtyMask_.fetch_or(1u << bandIndex, std::memory_order_release);
}

void AudioEngine::setBs2bPreset(BS2B::Preset preset) {
    bs2bPresetRequest_.store(static_cast<int>(preset), std::memory_order_release);
}

struct AudioEngine::PluginChain {
    std::vector<std::unique_ptr<PluginAudioFilter>> filters;
};

void AudioEngine::setPluginFilters(const std::vector<std::shared_ptr<LoadedPlugin>>& plugins) {
    std::shared_ptr<PluginChain> chain;
    if (!plugins.empty()) {
        chain = std::make_shared<PluginChain>();
        for (const auto& plugin : plugins) {
            if (auto filter = PluginAudioFilter::create(plugin, sampleRate_, channelCount_)) {
                chain->filters.push_back(std::move(filter));
            }
        }
        if (chain->filters.empty()) {
            chain.reset();
        }
    }
    {
        std::lock_guard<std::mutex> lock(pluginMutex_);
        pluginChain_ = std::move(chain);
    }
    pluginGeneration_.fetch_add(1, std::memory_order_release);
}

void AudioEngine::setBs2bEnabled(bool enabled) {
    bs2bEnabled_.store(enabled, std::memory_order_relaxed);
}

void AudioEngine::runEngineThread() {
    for (;;) {
        playQueue();  // returns when the queue is exhausted, on stop, or when a transport request interrupts it

        // Either a request interrupted playQueue(), or the last track has been
        // fully DECODED while up to several seconds of it are still queued for
        // the speakers. In the second case stay alive until they have been
        // heard, so seek / skip / playNow keep working through the final
        // stretch (otherwise dragging the seek bar near the end of the last
        // song would silently do nothing).
        bool runAgain = false;
        while (!stopRequested_) {
            if (applyTransportRequest(runAgain)) {
                break;
            }
            {
                // Something was enqueued after the producer had finished: carry
                // on with it right away. The previous track's tail is still in
                // the output buffer, so this is simply gapless.
                std::lock_guard<std::mutex> lock(queueMutex_);
                if (!queue_.empty()) {
                    runAgain = true;
                    break;
                }
            }
            if (outputBuffer_.empty()) {
                break;  // everything has been heard
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        if (!runAgain || stopRequested_) {
            break;
        }
    }
    runCache_.reset();
    running_ = false;
}

bool AudioEngine::applyTransportRequest(bool& runAgain) {
    const bool skip = skipPending_.exchange(false);
    const bool seek = seekPending_.exchange(false) && !skip;  // a skip overrides a seek
    if (!skip && !seek) {
        return false;
    }

    // What is audible, and which tracks have ALREADY been mixed into the
    // output buffer ahead of it. Those must not be lost: they go back in the
    // queue, because the buffer is about to be thrown away.
    const std::uint64_t pushed = framesPushed_.load(std::memory_order_acquire);
    const std::uint64_t consumed = consumedFrames();

    std::optional<TrackMarker> audible;
    std::vector<std::string> alreadyMixed;
    {
        std::lock_guard<std::mutex> lock(markersMutex_);
        std::size_t audibleIndex = markers_.size();
        for (std::size_t i = 0; i < markers_.size(); ++i) {
            if (markers_[i].outputFrame <= consumed) {
                audibleIndex = i;
            }
        }
        if (audibleIndex < markers_.size()) {
            audible = markers_[audibleIndex];
        }
        const std::size_t firstFuture = audibleIndex < markers_.size() ? audibleIndex + 1 : 0;
        for (std::size_t i = firstFuture; i < markers_.size(); ++i) {
            if (markers_[i].serial != (audible ? audible->serial : 0)) {
                alreadyMixed.push_back(markers_[i].path);
            }
        }
        markers_.erase(markers_.begin() + static_cast<std::ptrdiff_t>(firstFuture), markers_.end());
        if (audible) {
            serialCounter_ = audible->serial;  // keep serials dense: discarded future tracks never became audible
        }
    }

    if (seek && !audible) {
        return false;  // nothing is audible yet, so there is nothing to seek in
    }

    double seekTarget = 0.0;
    if (seek) {
        seekTarget = std::max(0.0, seekTargetSeconds_.load());
        if (audible->durationSeconds > 0.0) {
            seekTarget = std::min(seekTarget, std::max(0.0, audible->durationSeconds - 0.05));
        }
    }

    // The flush makes everything queued count as "consumed", which would make
    // the audible track's position leap forward until the restarted playback
    // registers its own marker. So: snapshots hold their last view while the
    // flush runs, then the audible marker is re-anchored at the flush point -
    // a skip holds the old position, a seek shows its target.
    {
        std::lock_guard<std::mutex> lock(markersMutex_);
        if (seek && audible) {
            lastView_.positionSeconds = seekTarget;
        }
        flushing_ = true;
    }
    sink_->discardBuffered();
    {
        std::lock_guard<std::mutex> lock(markersMutex_);
        if (audible && !markers_.empty()) {
            const long positionFrames =
                seek ? std::lround(seekTarget * audible->sampleRate)
                     : audible->trackFrameAtStart + static_cast<long>(consumed - audible->outputFrame);
            markers_.back().outputFrame = pushed;
            markers_.back().trackFrameAtStart = positionFrames;
        }
        flushing_ = false;
    }

    std::lock_guard<std::mutex> lock(queueMutex_);

    // A track that was popped from the queue but hadn't reached the output yet
    // (still opening/analysing) belongs with the "already mixed" ones: the
    // producer that held it has been stopped, so put it back in line.
    if (inFlightPath_) {
        const std::string last = !alreadyMixed.empty() ? alreadyMixed.back() : (audible ? audible->path : std::string());
        if (*inFlightPath_ != last) {
            alreadyMixed.push_back(*inFlightPath_);
        }
        inFlightPath_.reset();
    }

    if (skip && pendingOrder_) {
        // playOrder(): the caller's list replaces everything, including what was mixed ahead.
        queue_.assign(pendingOrder_->begin(), pendingOrder_->end());
        pendingOrder_.reset();
        playNowPath_.reset();
        runAgain = !queue_.empty();
        return true;
    }
    if (skip) {
        // [playNow track], then what was already mixed in, then the rest of the queue.
        std::vector<std::string> front;
        if (playNowPath_) {
            front.push_back(*playNowPath_);
            playNowPath_.reset();
        }
        front.insert(front.end(), alreadyMixed.begin(), alreadyMixed.end());
        queue_.insert(queue_.begin(), front.begin(), front.end());
        runAgain = !queue_.empty();
        return true;
    }

    const double target = seekTarget;
    std::vector<std::string> front{audible->path};
    front.insert(front.end(), alreadyMixed.begin(), alreadyMixed.end());
    queue_.insert(queue_.begin(), front.begin(), front.end());
    restartRun_ = true;
    restartOffsetSeconds_ = target;
    runAgain = true;
    return true;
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
        std::shared_ptr<SkipRegistry> skip;
    };
    auto takeSettings = [this]() {
        std::lock_guard<std::mutex> lock(settingsMutex_);
        Settings s{transitionMode_, transitionOptions_, crossfadeDurationSeconds_, transitionLogger_,
                   firstTrackStartOffsetSeconds_, skipRegistry_};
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
        inFlightPath_ = path;  // not yet registered as a marker: keep it visible (see header)
        return path;
    };
    auto peekNextPath = [this]() -> std::optional<std::string> {
        std::lock_guard<std::mutex> lock(queueMutex_);
        if (queue_.empty()) {
            return std::nullopt;
        }
        return queue_.front();
    };

    auto startSlot = [this](const std::string& path, double startSeconds = 0.0) {
        auto slot = std::make_unique<TrackSlot>(path, kTrackBufferCapacity);
        TrackSlot* rawSlot = slot.get();

        rawSlot->thread = std::thread([this, rawSlot, path, startSeconds]() {
            auto onSamples = [this, rawSlot](const float* samples, int sampleCount) {
                const int total = sampleCount * rawSlot->info.channelCount;
                for (int i = 0; i < total; ++i) {
                    while (!rawSlot->buffer.push(samples[i]) && !stopRequested_ && !rawSlot->cancelled) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    }
                }
            };

            AudioDecoder decoder;
            decoder.setOutputFormat(static_cast<int>(std::lround(sampleRate_)), channelCount_);  // one format for every track
            bool ok = decoder.decode(path, rawSlot->info, onSamples,
                                     [this, rawSlot]() { return !stopRequested_.load() && !rawSlot->cancelled.load(); },
                                     startSeconds);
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
        // Kept for the whole start()..end-of-playback span, so a seek or skip
        // (which restarts playQueue) doesn't re-analyse tracks it already has.
        if (!runCache_) {
            runCache_ = std::make_shared<TrackAnalysisCache>();
        }
        analysisOwner = runCache_;
    }
    TrackAnalysisCache& analysis = *analysisOwner;
    const auto shouldAbort = [this]() { return stopRequested_.load(); };

    const auto firstPath = popNextPath();
    if (!firstPath) {
        return;
    }
    const bool isRestart = restartRun_;
    const double restartOffset = isRestart ? restartOffsetSeconds_ : 0.0;
    restartRun_ = false;
    restartOffsetSeconds_ = 0.0;
    std::unique_ptr<TrackSlot> current = startSlot(*firstPath, restartOffset);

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
    bool markerAlreadyAdded = false;  // a crossfade registers the incoming track's marker itself

    // After a tempo-matched transition the new song starts at the other song's speed and glides back to its own.
    VariableSpeedReader glideReader(channelCount_);
    long glideLeft = 0;
    long glideTotal = 1;
    double glideFrom = 1.0;
    double rateDrift = 0.0;  // source frames gained or lost against output frames, moved into the timeline whole
    constexpr double kGlideSeconds = 6.0;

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
        if (isFirstTrack && isRestart) {
            timelineOffsetFrames = std::lround(restartOffset * sampleRate);
        } else if (isFirstTrack && settings.firstTrackStartOffsetSeconds > 0.0) {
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
        const bool continuesRestartedTrack = isFirstTrack && isRestart;
        isFirstTrack = false;

        if (!markerAlreadyAdded) {
            addMarker(framesPushed_.load(), current->path, sampleRate, current->info.durationSeconds,
                      timelineOffsetFrames, !continuesRestartedTrack);
        }
        markerAlreadyAdded = false;

        // Start analysing the next track right away so its plan is ready in time.
        if (smart) {
            if (const auto upcoming = peekNextPath()) {
                analysis.request(*upcoming);
            }
        }

        // ---- The non-music stretches of this song (see setSkipRegistry) ----
        // Everything below that talks about "the end of the song" means the end of its MUSIC: the start of a
        // trailing stretch that is skipped. The stretches are on the song's own timeline, like timelinePosition.
        const double songSeconds = current->info.durationSeconds;
        std::vector<SkipRegion> skipRegions;
        std::vector<std::pair<long, long>> regionFrames;  // the same, in frames: [first, last)
        std::uint64_t skipGeneration = 0;
        long totalFrames = 0;                 // the end of the music, in frames (0: length unknown)
        long simpleFadeFrames = std::lround(settings.crossfadeSeconds * sampleRate);
        const long fullFadeFrames = simpleFadeFrames;
        auto loadSkipRegions = [&]() {
            skipRegions.clear();
            regionFrames.clear();
            double musicEnd = songSeconds;
            simpleFadeFrames = fullFadeFrames;
            if (settings.skip) {
                skipGeneration = settings.skip->generation();
                skipRegions = normalizeSkipRegions(settings.skip->get(current->path), songSeconds);
                if (!skipRegions.empty()) {
                    musicEnd = effectiveEdges(skipRegions, songSeconds).endSeconds;
                    // A plain crossfade must not run over a stretch in the middle either.
                    const OutgoingFit fit =
                        fitOutgoingEnd(skipRegions, musicEnd, settings.crossfadeSeconds + 0.5, 0.2);
                    musicEnd = fit.endSeconds;
                    if (fit.fadeCapSeconds < settings.crossfadeSeconds) {
                        simpleFadeFrames = std::lround(std::max(0.0, fit.fadeCapSeconds) * sampleRate);
                    }
                    for (const SkipRegion& r : skipRegions) {
                        regionFrames.emplace_back(std::lround(r.startSeconds * sampleRate),
                                                  std::lround(r.endSeconds * sampleRate));
                    }
                }
            }
            totalFrames = std::lround(musicEnd * sampleRate);
        };
        loadSkipRegions();

        std::unique_ptr<TrackSlot> next;
        std::optional<TrackAnalysis> nextAnalysis;
        double nextGain = 1.0;
        bool triggered = false;
        bool fadeCompleted = false;
        long framesPlayed = 0;
        long fadeFrames = 0;
        long skipFrames = 0;
        VariableSpeedReader incomingReader(channelCount_);
        double incomingRate = 1.0;
        double plannedIncomingRate = 1.0;

        // The Smart plan for the boundary after this track, once computable.
        bool planned = false;
        bool planGivenUp = false;
        std::string plannedPath;
        long plannedTriggerFrame = 0;
        long plannedFadeFrames = 0;
        long plannedSkipFrames = 0;
        bool plannedEntryFromSkip = false;  // the entry point is after a skipped stretch (not just a first beat)

        std::vector<float> outgoingFrame(static_cast<std::size_t>(channelCount_));
        std::vector<float> incomingFrame(static_cast<std::size_t>(channelCount_));
        std::vector<float> blended(static_cast<std::size_t>(channelCount_));
        std::vector<float> processed(static_cast<std::size_t>(channelCount_));

        bool interrupted = false;
        bool nextMarkerAdded = false;

        auto controlRequested = [&]() {
            return skipPending_.load(std::memory_order_acquire) || seekPending_.load(std::memory_order_acquire);
        };

        // Hands one finished frame to the output. Waits for room WITHOUT
        // pushing part of a frame (a half-pushed stereo frame would swap the
        // channels for the rest of the run), and gives up - returning false -
        // if a seek/skip arrives meanwhile: while paused the buffer stays full,
        // and the request must not wait for resume.
        const std::size_t freeNeeded = static_cast<std::size_t>(channelCount_);
        auto pushOutput = [&](const float* frame) -> bool {
            while (outputBuffer_.capacity() - 1 - outputBuffer_.size() < freeNeeded) {
                if (stopRequested_.load() || controlRequested()) {
                    return false;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            float mono = 0.0f;
            for (int ch = 0; ch < channelCount_; ++ch) {
                outputBuffer_.push(frame[ch]);  // room was checked above, so this cannot fail
                mono += frame[ch];
            }
            const std::uint64_t index = framesPushed_.load(std::memory_order_relaxed);
            history_[static_cast<std::size_t>(index & (kHistoryFrames - 1))] = mono / static_cast<float>(channelCount_);
            framesPushed_.store(index + 1, std::memory_order_release);
            return true;
        };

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

            // Plan on the music that is left: the fade-out belongs at the end of this song's MUSIC and the next
            // song is entered at the start of ITS music (see setSkipRegistry), so a removed stretch is never
            // part of the transition.
            TransitionOptions options = settings.options;
            TrackAnalysis outgoingView = *currentAnalysis;
            TrackAnalysis incomingView = *upcomingAnalysis;
            double incomingEntrySeconds = 0.0;
            if (!skipRegions.empty()) {
                const double window = options.maxCrossfadeSeconds + 2.5;
                const OutgoingFit fit = fitOutgoingEnd(skipRegions, totalFrames > 0 ? static_cast<double>(totalFrames) / sampleRate : 0.0,
                                                       window, options.minCrossfadeSeconds);
                outgoingView = analysisForOutgoing(*currentAnalysis, fit.endSeconds);
                options.maxCrossfadeSeconds = std::min(options.maxCrossfadeSeconds, fit.fadeCapSeconds);
                options.minCrossfadeSeconds = std::min(options.minCrossfadeSeconds, options.maxCrossfadeSeconds);
                options.preferredCrossfadeSeconds = std::min(options.preferredCrossfadeSeconds, options.maxCrossfadeSeconds);
            }
            if (settings.skip) {
                const auto upcomingRegions =
                    normalizeSkipRegions(settings.skip->get(*upcoming), upcomingAnalysis->durationSeconds);
                if (!upcomingRegions.empty()) {
                    const double entry = effectiveEdges(upcomingRegions, upcomingAnalysis->durationSeconds).startSeconds;
                    incomingEntrySeconds = fitIncomingStart(upcomingRegions, entry, options.maxCrossfadeSeconds + 2.5);
                    incomingView = analysisForIncoming(*upcomingAnalysis, incomingEntrySeconds);
                }
            }
            const TransitionPlan plan = planTransition(outgoingView, incomingView, options);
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
            plannedSkipFrames = std::lround(std::max(plan.incomingStartSeconds, incomingEntrySeconds) * sampleRate);
            plannedEntryFromSkip = incomingEntrySeconds > 0.0;
            plannedIncomingRate = plan.incomingRate;
            log("Plan: " + plan.summary + " Fade " + describeSeconds(plan.crossfadeSeconds) + " from " +
                describeSeconds(plan.crossfadeStartSeconds) + ", entering next track at " +
                describeSeconds(plan.incomingStartSeconds) + ".");
        };

        while (!stopRequested_) {
            // A seek / skip / playNow request: stop producing. The request is
            // resolved against what is AUDIBLE (not what has been mixed ahead)
            // by applyTransportRequest(), after which playback restarts.
            if (controlRequested()) {
                interrupted = true;
                break;
            }

            // Stretches that arrived late (the service answered after the song began) are picked up here.
            if (settings.skip && !triggered && (framesPlayed & 2047) == 0 &&
                settings.skip->generation() != skipGeneration) {
                loadSkipRegions();
                if (planned) {
                    planned = false;  // the edges may have moved: plan the boundary again
                    planGivenUp = false;
                }
            }

            // Not music: jump over it. The frames are read and thrown away (they are already decoded or being
            // decoded ahead), and the position the listener sees is told about the jump. Not during a fade
            // (a stretch is never inside one, see fitOutgoingEnd) and not while the speed is still easing
            // back to the song's own after a tempo-matched entry (a few seconds; the jump follows).
            if (!regionFrames.empty() && !next && !glideReader.active()) {
                const long here = timelineOffsetFrames + framesPlayed;
                long jumpTo = -1;
                for (const auto& region : regionFrames) {
                    if (here >= region.first && here < region.second) {
                        jumpTo = region.second;
                        break;
                    }
                }
                if (jumpTo >= 0) {
                    std::vector<float> thrownAway(static_cast<std::size_t>(channelCount_));
                    long position = here;
                    bool reached = true;
                    while (position < jumpTo) {
                        if (stopRequested_ || controlRequested()) {
                            reached = false;
                            break;
                        }
                        if (!popFrameOrFinished(current->buffer, thrownAway.data(), channelCount_, stopRequested_,
                                                current->finished)) {
                            reached = false;
                            break;
                        }
                        ++framesPlayed;
                        ++position;
                    }
                    if (reached) {
                        log("Skipped a non-music stretch of " + current->path + " (" +
                            describeSeconds(static_cast<double>(jumpTo - here) / sampleRate) + ").");
                        addMarker(framesPushed_.load(), current->path, sampleRate, current->info.durationSeconds,
                                  timelineOffsetFrames + framesPlayed, false);
                        continue;  // look again from the new place (two stretches may follow each other)
                    }
                    if (stopRequested_ || controlRequested()) {
                        continue;  // the loop head deals with it
                    }
                    break;  // the song ended inside the stretch
                }
            }

            bool gotFrame = false;
            if (glideReader.active()) {
                // Still gliding from the speed the transition used back to this song's own.
                const double rate = glideLeft > 0 ? 1.0 + (glideFrom - 1.0) * static_cast<double>(glideLeft) / static_cast<double>(glideTotal) : 1.0;
                gotFrame = glideReader.next(outgoingFrame.data(), rate, [&](float* frame) { return popFrame(current->buffer, frame, channelCount_); });
                if (gotFrame) {
                    if (glideLeft > 0 && --glideLeft == 0) {
                        glideReader.finish();
                    }
                    rateDrift += rate - 1.0;
                    if (std::abs(rateDrift) >= 1.0) {
                        const long whole = static_cast<long>(rateDrift);
                        timelineOffsetFrames += whole;  // the song's own clock runs a little faster or slower than the output's
                        rateDrift -= static_cast<double>(whole);
                    }
                }
            } else {
                gotFrame = popFrame(current->buffer, outgoingFrame.data(), channelCount_);
            }
            if (!gotFrame) {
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

                // Gapless off and no crossfade: let the song play out, and leave a pause before the next one.
                const bool leaveGap = !gapless_.load(std::memory_order_relaxed) && simpleFadeFrames <= 0 && !planned;
                if (timelinePosition >= triggerFrame && !leaveGap) {
                    triggered = true;

                    if (const auto nextPath = popNextPath()) {
                        const bool usePlan = planned && plannedPath == *nextPath;

                        // Where in the next song it is entered: its first beat when the plan says so, and in any
                        // case after a skipped stretch at its start. A far entry point is reached by seeking the
                        // decoder, so the fade-out is not left waiting while a long intro is read and thrown away.
                        long entryFrames = usePlan ? plannedSkipFrames : 0;
                        bool entryFromSkip = usePlan && plannedEntryFromSkip;
                        if (!usePlan && settings.skip) {
                            const auto entryRegions = normalizeSkipRegions(settings.skip->get(*nextPath), 0.0);
                            if (!entryRegions.empty()) {
                                const double entry = effectiveEdges(entryRegions, 0.0).startSeconds;
                                entryFrames = std::lround(
                                    fitIncomingStart(entryRegions, entry, settings.crossfadeSeconds + 0.5) * sampleRate);
                                entryFromSkip = entryFrames > 0;
                            }
                        }
                        const bool seekToEntry = entryFromSkip && entryFrames >= std::lround(kSeekEntrySeconds * sampleRate);
                        next = startSlot(*nextPath, seekToEntry ? static_cast<double>(entryFrames) / sampleRate : 0.0);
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
                        skipFrames = entryFrames;
                        crossfader_.start(static_cast<int>(fadeFrames));

                        if (!usePlan) {
                            log("Crossfade (equal power) of " + describeSeconds(static_cast<double>(fadeFrames) / sampleRate) +
                                " into " + *nextPath);
                        }

                        // The incoming track becomes the audible one half-way through the fade.
                        while (!stopRequested_ && next->info.sampleRate == 0 && !next->finished) {
                            std::this_thread::sleep_for(std::chrono::milliseconds(1));
                        }
                        if (next->info.sampleRate > 0) {
                            addMarker(framesPushed_.load() + static_cast<std::uint64_t>(fadeFrames / 2), *nextPath,
                                      static_cast<double>(next->info.sampleRate), next->info.durationSeconds,
                                      skipFrames + fadeFrames / 2, true);
                            nextMarkerAdded = true;
                        }

                        // Enter the incoming track on its first beat: discard its lead-in (unless the decoder
                        // already started there).
                        for (long i = 0; !seekToEntry && i < skipFrames && !stopRequested_; ++i) {
                            if (!popFrameOrFinished(next->buffer, incomingFrame.data(), channelCount_,
                                                    stopRequested_, next->finished)) {
                                break;
                            }
                        }
                        // Tempo sync: the incoming track plays a little faster or slower so its beats stay on ours.
                        incomingRate = usePlan ? plannedIncomingRate : 1.0;
                        if (std::abs(incomingRate - 1.0) > 1e-6) {
                            incomingReader.start();
                            incomingReader.resetAdvanced();
                            log("Tempo sync: the incoming track plays at " + std::to_string(std::lround(incomingRate * 1000.0) / 10.0) + " % of its speed.");
                        }
                    }
                }
            }

            const float* finalFrame = outgoingFrame.data();

            if (next && crossfader_.isActive()) {
                bool gotIncoming = incomingReader.active()
                    ? incomingReader.next(incomingFrame.data(), incomingRate, [&](float* frame) {
                          return popFrameOrFinished(next->buffer, frame, channelCount_, stopRequested_, next->finished);
                      })
                    : popFrameOrFinished(next->buffer, incomingFrame.data(), channelCount_, stopRequested_, next->finished);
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
            // DSP changes asked for by the UI thread are applied here, on the thread that runs the filters.
            if (const std::uint32_t dirty = eqDirtyMask_.exchange(0, std::memory_order_acquire); dirty != 0) {
                for (int band = 0; band < Equalizer::kBandCount; ++band) {
                    if ((dirty & (1u << band)) != 0) {
                        eq_.setBandGain(band, eqTargetDb_[static_cast<std::size_t>(band)].load(std::memory_order_relaxed));
                    }
                }
            }
            if (const int preset = bs2bPresetRequest_.exchange(-1, std::memory_order_acquire); preset >= 0 && channelCount_ == 2) {
                bs2b_.prepare(sampleRate_, static_cast<BS2B::Preset>(preset));
            }
            eq_.process(processed.data(), 1);
            if (channelCount_ == 2 && bs2bEnabled_.load(std::memory_order_relaxed)) {
                bs2b_.process(processed.data(), 1);
            }
            if (const std::uint32_t generation = pluginGeneration_.load(std::memory_order_acquire); generation != seenPluginGeneration_) {
                std::lock_guard<std::mutex> lock(pluginMutex_);
                activeChain_ = pluginChain_;
                seenPluginGeneration_ = generation;
            }
            if (activeChain_) {
                for (auto& filter : activeChain_->filters) {
                    filter->process(processed.data(), 1);
                }
            }
            if (channelCount_ >= 2 && monoOutput_.load(std::memory_order_relaxed)) {
                float sum = 0.0f;
                for (float sample : processed) sum += sample;
                const float average = sum / static_cast<float>(channelCount_);
                for (float& sample : processed) sample = average;
            }
            // Safety net: a boost, an EQ gain or two loud tracks summing in a
            // fade must never exceed full scale.
            for (float& sample : processed) {
                sample = std::clamp(sample, -1.0f, 1.0f);
            }

            if (!pushOutput(processed.data())) {
                continue;  // interrupted by a skip/seek (or stop): the loop head handles it
            }

            // The fade is complete: the outgoing track is no longer needed
            // even if it has audio left (a beat-aligned fade can end early).
            if (next && !crossfader_.isActive()) {
                fadeCompleted = true;
                break;
            }
        }

        if (interrupted) {
            // Abandon everything in flight; applyTransportRequest() takes over.
            current->cancelled = true;
            if (current->thread.joinable()) {
                current->thread.join();
            }
            if (next) {
                next->cancelled = true;
                if (next->thread.joinable()) {
                    next->thread.join();
                }
            }
            return;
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
            // At a changed speed the incoming song has moved through more or less of itself than the fade lasted.
            const long sourcePlayed = incomingReader.active() ? std::lround(incomingReader.sourceFramesAdvanced()) : fadePlayed;
            current = std::move(next);
            timelineOffsetFrames = skipFrames + sourcePlayed;
            if (incomingReader.active()) {
                std::swap(glideReader, incomingReader);  // the reader carries on with the song, easing back to its own speed
                glideFrom = incomingRate;
                glideTotal = std::max(1L, std::lround(kGlideSeconds * sampleRate));
                glideLeft = glideTotal;
                rateDrift = 0.0;
            } else {
                glideReader.stop();
            }
            currentAnalysis = nextAnalysis;
            currentGain = nextGain;
            analysisResolved = true;
            markerAlreadyAdded = nextMarkerAdded;
        } else {
            auto nextPath = popNextPath();
            if (nextPath && !gapless_.load(std::memory_order_relaxed) && simpleFadeFrames <= 0) {
                const std::vector<float> silence(static_cast<std::size_t>(channelCount_), 0.0f);
                const long gapFrames = std::lround(kTrackGapSeconds * sampleRate);
                for (long i = 0; i < gapFrames && !controlRequested() && !stopRequested_; ++i) {
                    if (!pushOutput(silence.data())) break;
                }
            }
            glideReader.stop();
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
