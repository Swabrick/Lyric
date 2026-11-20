#include "Lyric/core/AudioEngine.hpp"
#include "Lyric/core/FramePop.hpp"
#include "Lyric/core/VariableSpeedReader.hpp"

#include "Lyric/core/PluginLoader.hpp"

#include "Lyric/core/AudioDecoder.hpp"
#include "Lyric/core/AudioOutput.hpp"
#include "Lyric/core/AudioThread.hpp"
#include "Lyric/core/TrackAnalysisCache.hpp"

#include <algorithm>
#include <array>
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
    void setStreaming(bool streaming) override { output_.setStreaming(streaming); }
    bool selectDevice(const std::string& opaqueId) override { return output_.selectDevice(opaqueId); }
    AudioRouteInfo route() const override { return output_.route(); }
    bool isRealTime() const override { return true; }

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

    // The engine thread reads decoded audio through a small staging area: one bulk pop per ~2000 frames instead
    // of an atomic pop per sample. (Engine thread only.)
    static constexpr std::size_t kStageSamples = 4096;
    std::array<float, kStageSamples> stage{};
    std::size_t stageLen = 0;
    std::size_t stagePos = 0;

    /// One whole frame, without waiting. False when there is not a complete frame decoded yet.
    bool popFrame(float* outFrame, int channelCount) {
        const std::size_t ch = static_cast<std::size_t>(channelCount);
        if (stagePos + ch > stageLen) {
            const std::size_t available = buffer.size();
            const std::size_t whole = std::min(kStageSamples - kStageSamples % ch, available - available % ch);
            if (whole == 0) {
                return false;
            }
            stageLen = buffer.popMany(stage.data(), whole);
            stagePos = 0;
            if (stageLen < ch) {
                stageLen = 0;
                return false;
            }
        }
        std::copy(stage.begin() + static_cast<std::ptrdiff_t>(stagePos),
                  stage.begin() + static_cast<std::ptrdiff_t>(stagePos + ch), outFrame);
        stagePos += ch;
        return true;
    }

    /// Like popFrame, but waits (briefly, repeatedly) for samples to appear - UNLESS the decoder has finished
    /// and nothing is left, in which case it returns false ("nothing more is coming").
    bool popFrameBlocking(float* outFrame, int channelCount, const std::atomic<bool>& stopRequested) {
        for (;;) {
            const bool done = finished.load(std::memory_order_acquire);
            if (popFrame(outFrame, channelCount)) {
                return true;
            }
            if (stopRequested.load() || done) {
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
};

std::string describeSeconds(double seconds) {
    std::ostringstream text;
    text.setf(std::ios::fixed);
    text.precision(2);
    text << seconds << " s";
    return text.str();
}

} // namespace

AudioEngine::AudioEngine()
    : outputBuffer_(kOutputBufferCapacity),
      sink_(std::make_unique<DeviceSink>()),
      history_(kHistoryFrames, 0.0f),
      loudnessCache_(std::make_shared<LoudnessCache>()) {
    loudnessSettings_.mode = LoudnessMode::Off;  // the library default is untouched audio; the app turns it on
}

AudioEngine::AudioEngine(std::unique_ptr<IAudioSink> sink)
    : outputBuffer_(kOutputBufferCapacity),
      sink_(std::move(sink)),
      history_(kHistoryFrames, 0.0f),
      loudnessCache_(std::make_shared<LoudnessCache>()) {
    loudnessSettings_.mode = LoudnessMode::Off;
}

AudioEngine::~AudioEngine() {
    stop();
}

bool AudioEngine::prepare(double sampleRate, int channelCount) {
    if (running_) {
        return false; // don't reconfigure while playing
    }

    sampleRate_ = sampleRate;
    channelCount_ = channelCount;

    dsp_.prepare(sampleRate_, channelCount_);
    dsp_.setCrossfeed(bs2bEnabled_.load(), static_cast<BS2B::Preset>(bs2bPreset_.load()));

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
    dsp_.resetHistory();
    outputPrimed_ = false;

    if (!sink_->start(outputBuffer_, static_cast<int>(sampleRate_), channelCount_)) {
        return false;
    }
    paused_ = false;
    sink_->setPaused(false);
    sink_->setVolume(volume_.load());
    sink_->setStreaming(true);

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
    sink_->setStreaming(false);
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
    dsp_.setEqBandGain(bandIndex, gainDb);  // glides to the new value; heard within the output queue length
}

void AudioEngine::setBs2bPreset(BS2B::Preset preset) {
    bs2bPreset_.store(static_cast<int>(preset), std::memory_order_relaxed);
    dsp_.setCrossfeed(bs2bEnabled_.load(std::memory_order_relaxed), preset);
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
    dsp_.setCrossfeed(enabled, static_cast<BS2B::Preset>(bs2bPreset_.load(std::memory_order_relaxed)));
}

void AudioEngine::setLoudnessSettings(const LoudnessSettings& settings) {
    {
        std::lock_guard<std::mutex> lock(settingsMutex_);
        loudnessSettings_ = settings;
    }
    loudnessGeneration_.fetch_add(1, std::memory_order_release);
    // The limiter and the normaliser share one ceiling: songs are balanced up to it and nothing passes it.
    dsp_.setLimiter(true, resolveLoudness(settings).ceilingDbtp);
}

LoudnessSettings AudioEngine::loudnessSettings() const {
    std::lock_guard<std::mutex> lock(const_cast<std::mutex&>(settingsMutex_));
    return loudnessSettings_;
}

void AudioEngine::setLoudnessCache(std::shared_ptr<LoudnessCache> cache) {
    if (!cache) {
        return;
    }
    std::lock_guard<std::mutex> lock(settingsMutex_);
    loudnessCache_ = std::move(cache);
}

void AudioEngine::setAlbumKeyResolver(std::function<std::string(const std::string&)> resolver) {
    std::lock_guard<std::mutex> lock(settingsMutex_);
    albumResolver_ = std::move(resolver);
}

void AudioEngine::setOutputQueueMs(int ms) {
    outputQueueMs_.store(std::clamp(ms, 40, 30000), std::memory_order_relaxed);
}

bool AudioEngine::setOutputDevice(const std::string& opaqueId) {
    return sink_->selectDevice(opaqueId);
}

std::string AudioEngine::outputDeviceId() const {
    return sink_->route().deviceId;
}

TransitionReport AudioEngine::lastTransition() const {
    std::lock_guard<std::mutex> lock(transitionMutex_);
    return transitionReport_;
}

LoudnessStatus AudioEngine::loudnessStatus() const {
    std::lock_guard<std::mutex> lock(loudnessStatusMutex_);
    return loudnessStatus_;
}

EngineTelemetry AudioEngine::telemetry() {
    EngineTelemetry t;
    t.dsp = dsp_.sample();
    t.route = sink_->route();
    t.engineStarvations = starvations_.load(std::memory_order_relaxed);
    t.outputQueueMs = outputQueueMs_.load(std::memory_order_relaxed);
    t.deviceBufferMs = t.route.bufferMs;
    const double limiterMs = sampleRate_ > 0.0 ? 1000.0 * static_cast<double>(t.dsp.latencyFrames) / sampleRate_ : 0.0;
    t.estimatedLatencyMs = static_cast<double>(t.outputQueueMs) + t.deviceBufferMs + limiterMs;
    t.loudness = loudnessStatus();
    t.transition = lastTransition();
    return t;
}

void AudioEngine::runEngineThread() {
    raiseCurrentThreadForAudio();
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
    dsp_.resetHistory();   // the limiter's delay line holds audio from the old position
    outputPrimed_ = false;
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
            if (const int delay = slotOpenDelayMs_.load(std::memory_order_relaxed); delay > 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(delay));  // (tests: a slow disk or network)
            }
            auto onSamples = [this, rawSlot](const float* samples, int sampleCount) {
                const std::size_t total = static_cast<std::size_t>(sampleCount) * static_cast<std::size_t>(rawSlot->info.channelCount);
                std::size_t done = 0;
                while (done < total) {
                    // One bulk push per attempt (a single atomic update), instead of one push per sample.
                    done += rawSlot->buffer.pushMany(samples + done, total - done);
                    if (done < total) {
                        if (stopRequested_ || rawSlot->cancelled) {
                            return;
                        }
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));  // the 8 s buffer is full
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

    // A song opened ahead of its turn is cancelled and joined however the loop is left (seek, skip, stop).
    struct SlotGuard {
        std::unique_ptr<TrackSlot> slot;
        ~SlotGuard() { release(); }
        void release() {
            if (slot) {
                slot->cancelled = true;
                if (slot->thread.joinable()) {
                    slot->thread.join();
                }
                slot.reset();
            }
        }
    };
    // Has the decoder opened the song and decoded enough (a quarter second) to start playing it without a wait?
    auto slotReady = [this](const TrackSlot& s) {
        if (s.failed.load() || s.finished.load()) {
            return true;  // nothing more is coming: waiting would not help (the normal failure path takes over)
        }
        if (s.info.sampleRate <= 0) {
            return false;
        }
        return s.buffer.size() >= static_cast<std::size_t>(0.25 * sampleRate_) * static_cast<std::size_t>(channelCount_);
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

    // ---- How long the engine may wait on slow work (analysis, opening a stream) ----
    // The speakers only have the audio already queued to play meanwhile, so for a real device the wait is limited to
    // what the queue can cover (less a margin); a sink that is faster than real time has nothing to underrun.
    const bool realTimeSink = sink_->isRealTime();
    auto waitBudget = [&](std::chrono::milliseconds wanted) {
        if (!realTimeSink) {
            return wanted;
        }
        const double queuedMs = 1000.0 * static_cast<double>(outputBuffer_.size()) /
                                (static_cast<double>(std::max(1, channelCount_)) * sampleRate_);
        const long budget = static_cast<long>(queuedMs - 70.0);
        return std::chrono::milliseconds(std::clamp<long>(budget, 0, static_cast<long>(wanted.count())));
    };

    // ---- Loudness balance ----
    LoudnessSettings loudSettings;
    ResolvedLoudness rules;
    std::shared_ptr<LoudnessCache> loudCache;
    std::function<std::string(const std::string&)> albumOf;
    std::uint32_t seenLoudnessGeneration = ~0u;
    auto refreshLoudnessSettings = [&]() {
        std::lock_guard<std::mutex> lock(settingsMutex_);
        seenLoudnessGeneration = loudnessGeneration_.load(std::memory_order_acquire);
        loudSettings = loudnessSettings_;
        loudCache = loudnessCache_;
        albumOf = albumResolver_;
        rules = resolveLoudness(loudSettings);
    };
    refreshLoudnessSettings();

    // The measured loudness of a song, if known: remembered earlier, or taken from a full analysis (Smart mode).
    // Starts a background measurement when it is not (the answer then arrives later).
    auto lookupLoudness = [&](const std::string& path, bool smartMode) -> std::optional<TrackLoudnessInfo> {
        if (auto known = loudCache->get(path)) {
            return known;
        }
        if (smartMode) {
            if (const auto full = analysis.get(path)) {
                const TrackLoudnessInfo info = loudnessInfoFrom(*full);
                loudCache->insert(path, info);
                return info;
            }
        }
        loudCache->request(path);
        return std::nullopt;
    };
    // The gain for a song; album mode keeps the album's first song's wanted gain for the rest of its songs.
    auto gainFor = [&](const std::string& path, const TrackLoudnessInfo& info, bool commit, bool* albumUsed) {
        std::optional<double> albumGain;
        std::string key;
        if (loudSettings.albumMode && albumOf) {
            key = albumOf(path);
            if (!key.empty() && key == albumKey_ && haveAlbumRef_) {
                albumGain = albumRefGainDb_;
            }
        }
        LoudnessGain g = computeLoudnessGain(info, rules, albumGain);
        if (albumUsed) {
            *albumUsed = albumGain.has_value();
        }
        if (commit && loudSettings.albumMode) {
            if (key.empty()) {
                albumKey_.clear();
                haveAlbumRef_ = false;
            } else if (key != albumKey_ || !haveAlbumRef_) {
                albumKey_ = key;
                albumRefGainDb_ = g.wantedDb;
                haveAlbumRef_ = true;
            }
        }
        return g;
    };
    auto publishLoudness = [&](const std::string& path, const std::optional<TrackLoudnessInfo>& info,
                               const LoudnessGain& g, bool albumUsed, bool pending) {
        LoudnessStatus s;
        s.path = path;
        s.active = rules.active;
        s.measured = info.has_value();
        s.pending = pending;
        s.targetLufs = rules.targetLufs;
        if (info) {
            s.integratedLufs = info->integratedLufs.value_or(0.0);
            s.loudnessRangeLu = info->loudnessRangeLu.value_or(0.0);
            s.truePeakDbtp = info->truePeakDbtp();
        }
        s.wantedDb = g.wantedDb;
        s.appliedDb = g.appliedDb;
        s.limit = g.limit;
        s.albumApplied = albumUsed;
        std::lock_guard<std::mutex> lock(loudnessStatusMutex_);
        loudnessStatus_ = s;
    };

    // Output block: frames are collected here, then pass through the DSP chain and go to the output queue in
    // one piece (instead of one frame at a time through every filter and atomic).
    constexpr int kBlockFrames = 512;
    std::vector<float> block(static_cast<std::size_t>(kBlockFrames) * static_cast<std::size_t>(channelCount_));
    int blockFill = 0;
    bool boundaryHold = false;   // a song change is near and the next song is a stream: queue deeper (see below)
    auto controlPending = [&]() {
        return skipPending_.load(std::memory_order_acquire) || seekPending_.load(std::memory_order_acquire);
    };
    // Waits until the output queue has room for `samples` more. It is kept SHORT on purpose (outputQueueMs_):
    // everything the user changes (EQ, bass, limiter) is applied to the block just before it enters the queue, so
    // it is heard that soon. Around a song change into a stream the queue is made deeper, because opening a
    // stream can take longer than a short queue lasts. False if a seek/skip/stop arrives meanwhile.
    auto waitForRoom = [&](std::size_t samples) -> bool {
        const std::size_t cap = outputBuffer_.capacity() - 1;
        for (;;) {
            std::size_t targetMs = static_cast<std::size_t>(outputQueueMs_.load(std::memory_order_relaxed));
            if (boundaryHold) {
                targetMs = std::max<std::size_t>(targetMs, 3500);
            }
            const std::size_t targetSamples = std::min<std::size_t>(
                cap, std::max<std::size_t>(static_cast<std::size_t>(sampleRate_ * static_cast<double>(targetMs) / 1000.0) *
                                               static_cast<std::size_t>(channelCount_),
                                           samples * 2));
            const std::size_t used = outputBuffer_.size();
            if (used + samples <= targetSamples) {
                if (outputPrimed_ && used == 0 && !paused_.load(std::memory_order_relaxed) && realTimeSink) {
                    // The speakers have eaten everything: the engine was too slow. Queue more from now on.
                    starvations_.fetch_add(1, std::memory_order_relaxed);
                    const int now = outputQueueMs_.load(std::memory_order_relaxed);
                    if (now < 600) {
                        outputQueueMs_.store(now + 50, std::memory_order_relaxed);
                    }
                }
                return true;
            }
            if (stopRequested_.load() || controlPending()) {
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    };
    auto pluginStage = [&](float* data, int frames) {
        if (const std::uint32_t generation = pluginGeneration_.load(std::memory_order_acquire); generation != seenPluginGeneration_) {
            std::lock_guard<std::mutex> lock(pluginMutex_);
            activeChain_ = pluginChain_;
            seenPluginGeneration_ = generation;
        }
        if (activeChain_) {
            for (auto& filter : activeChain_->filters) {
                filter->process(data, static_cast<std::size_t>(frames));
            }
        }
    };
    // Sends the collected frames through the DSP chain to the output. Called before anything that reads
    // framesPushed_ (track markers), when a block is full, and at the end.
    auto flushBlock = [&]() -> bool {
        if (blockFill == 0) {
            return true;
        }
        const int frames = blockFill;
        blockFill = 0;
        const std::size_t samples = static_cast<std::size_t>(frames) * static_cast<std::size_t>(channelCount_);
        if (!waitForRoom(samples)) {
            return false;  // interrupted: the block is dropped, the seek/skip/stop restarts from what is audible
        }
        float* data = block.data();
        dsp_.processTone(data, frames);   // headroom preamp, equalizer, bass, crossfeed
        pluginStage(data, frames);        // user plugins
        dsp_.processSafety(data, frames); // mono, true-peak limiter, last-resort guard
        // The limiter's lookahead delays the audio by a few frames; the leading silence that creates is dropped, so
        // the output stays exactly as long as the input (the tail is let out at the end of the queue).
        const int skip = static_cast<int>(dsp_.takeLeadingSkip(static_cast<std::size_t>(frames)));
        data += static_cast<std::size_t>(skip) * static_cast<std::size_t>(channelCount_);
        const int outFrames = frames - skip;
        const std::size_t outSamples = static_cast<std::size_t>(outFrames) * static_cast<std::size_t>(channelCount_);
        std::size_t pushedSamples = 0;
        while (pushedSamples < outSamples) {
            pushedSamples += outputBuffer_.pushMany(data + pushedSamples, outSamples - pushedSamples);
        }
        const std::uint64_t first = framesPushed_.load(std::memory_order_relaxed);
        for (int f = 0; f < outFrames; ++f) {
            float mono = 0.0f;
            for (int ch = 0; ch < channelCount_; ++ch) {
                mono += data[static_cast<std::size_t>(f) * static_cast<std::size_t>(channelCount_) + static_cast<std::size_t>(ch)];
            }
            history_[static_cast<std::size_t>((first + static_cast<std::uint64_t>(f)) & (kHistoryFrames - 1))] =
                mono / static_cast<float>(channelCount_);
        }
        framesPushed_.store(first + static_cast<std::uint64_t>(outFrames), std::memory_order_release);
        outputPrimed_ = true;
        return true;
    };
    sink_->setStreaming(true);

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
    double currentGain = 1.0;          // the gain the song should have (linear)
    double currentGainApplied = 1.0;   // the gain applied right now: it glides to currentGain
    std::optional<TrackLoudnessInfo> currentLoud;
    bool currentLoudKnown = false;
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
            currentLoud.reset();
            currentLoudKnown = false;
            currentGain = 1.0;
            currentGainApplied = 1.0;
            refreshLoudnessSettings();
            if (smart) {
                analysis.request(current->path);
                if (analysis.state(current->path) == TrackAnalysisCache::State::Pending) {
                    log("Analysing " + current->path + " ...");
                }
                // Playback does not wait for the analysis on a real device (see waitBudget): the plan is made
                // when it is ready, and the song's loudness gain glides in.
                analysis.waitFor(current->path, waitBudget(std::chrono::seconds(30)), shouldAbort);
                currentAnalysis = analysis.get(current->path);
            }
            if (rules.active) {
                if (!smart) {
                    loudCache->request(current->path);
                }
                loudCache->waitFor(current->path, waitBudget(std::chrono::seconds(5)), shouldAbort);
                currentLoud = lookupLoudness(current->path, smart);
                if (currentLoud) {
                    bool albumUsed = false;
                    const LoudnessGain g = gainFor(current->path, *currentLoud, true, &albumUsed);
                    currentGain = dbToLinear(g.appliedDb);
                    currentGainApplied = currentGain;  // known before the first sample: no glide
                    currentLoudKnown = true;
                    publishLoudness(current->path, currentLoud, g, albumUsed, false);
                } else {
                    publishLoudness(current->path, std::nullopt, LoudnessGain{0.0, 0.0, GainLimit::NoMeasurement, -120.0},
                                    false, true);
                }
            } else {
                // Normalisation is off: the older Smart-mode loudness matching still works as it did.
                if (smart && currentAnalysis && settings.options.matchLoudness) {
                    currentGain = dbToLinear(trackGainDb(*currentAnalysis, settings.options));
                    currentGainApplied = currentGain;
                } else if (smart && !currentAnalysis) {
                    log("No analysis for " + current->path + " yet - playing it as-is.");
                }
                publishLoudness(current->path, std::nullopt, LoudnessGain{0.0, 0.0, GainLimit::Off, -120.0}, false, false);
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
                if (!current->popFrameBlocking(discard.data(), channelCount_, stopRequested_)) {
                    break;
                }
            }
            timelineOffsetFrames = skip;
        }
        const bool continuesRestartedTrack = isFirstTrack && isRestart;
        isFirstTrack = false;

        if (!markerAlreadyAdded) {
            flushBlock();  // everything of the previous song must be counted before this song's marker
            addMarker(framesPushed_.load(), current->path, sampleRate, current->info.durationSeconds,
                      timelineOffsetFrames, !continuesRestartedTrack);
        }
        markerAlreadyAdded = false;

        // Start analysing the next track right away so its plan and loudness are ready in time.
        boundaryHold = false;
        bool upcomingIsStream = false;
        if (const auto upcoming = peekNextPath()) {
            if (smart) {
                analysis.request(*upcoming);
            }
            if (rules.active) {
                loudCache->request(*upcoming);
            }
            upcomingIsStream = AudioDecoder::isRemote(*upcoming);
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
        double nextGainApplied = 1.0;
        std::optional<TrackLoudnessInfo> nextLoud;
        bool nextLoudKnown = false;
        LoudnessGain nextLoudGain;
        bool nextAlbumUsed = false;
        const double gainSlew = 1.0 - std::exp(-1.0 / (0.35 * sampleRate));  // ~1 s to settle
        bool triggered = false;
        SlotGuard prefetch;              // the next song, opened ahead of time
        std::string prefetchedPath;
        double prefetchedStart = 0.0;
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
        EnvelopeSpec plannedEnvelope = EnvelopeSpec::equalPower();
        bool plannedCorrelationAware = false;
        bool plannedBassHandover = false;
        TransitionReport plannedReport;
        // With transition intelligence on (Smart mode), a boundary that could not be planned gets a SHORT plain fade
        // instead of the long generic overlap: without knowing the music, a long overlap is the riskiest thing to do.
        const bool intelligent = smart && settings.options.intelligence != TransitionIntelligence::Off;
        const auto fallbackFade = [&]() {
            return intelligent ? std::min(simpleFadeFrames, std::lround(settings.options.fallbackSeconds * sampleRate)) : simpleFadeFrames;
        };
        // Where in the next song it is entered: its first beat when the plan says so, and in any case after a
        // skipped stretch at its start. A far entry point is reached by seeking the decoder, so the fade-out is not
        // left waiting while a long intro is read and thrown away. (Used both to open the song ahead of time and
        // when the change happens: the two must agree.)
        struct EntryChoice {
            long frames = 0;
            bool fromSkip = false;
            bool seek = false;
        };
        const auto computeEntry = [&](const std::string& nextSongPath, bool usePlanned) {
            EntryChoice e;
            e.frames = usePlanned ? plannedSkipFrames : 0;
            e.fromSkip = usePlanned && plannedEntryFromSkip;
            if (!usePlanned && settings.skip) {
                const auto entryRegions = normalizeSkipRegions(settings.skip->get(nextSongPath), 0.0);
                if (!entryRegions.empty()) {
                    const double entry = effectiveEdges(entryRegions, 0.0).startSeconds;
                    e.frames = std::lround(fitIncomingStart(entryRegions, entry, settings.crossfadeSeconds + 0.5) * sampleRate);
                    e.fromSkip = e.frames > 0;
                }
            }
            e.seek = e.fromSkip && e.frames >= std::lround(kSeekEntrySeconds * sampleRate);
            return e;
        };

        std::vector<float> outgoingFrame(static_cast<std::size_t>(channelCount_));
        std::vector<float> incomingFrame(static_cast<std::size_t>(channelCount_));
        std::vector<float> blended(static_cast<std::size_t>(channelCount_));

        bool interrupted = false;
        bool nextMarkerAdded = false;

        auto controlRequested = [&]() {
            return skipPending_.load(std::memory_order_acquire) || seekPending_.load(std::memory_order_acquire);
        };

        auto tryPlan = [&](long timelinePosition) {
            if (!currentAnalysis) {
                // The song's own analysis may still be running (playback did not wait for it).
                currentAnalysis = analysis.get(current->path);
                if (!currentAnalysis) {
                    if (analysis.state(current->path) == TrackAnalysisCache::State::Pending) {
                        const long urgent = totalFrames - std::lround((settings.options.maxCrossfadeSeconds + 2.0) * sampleRate);
                        if (timelinePosition < urgent) {
                            return;  // plenty of time: try again later
                        }
                        analysis.waitFor(current->path, waitBudget(std::chrono::seconds(3)), shouldAbort);
                        currentAnalysis = analysis.get(current->path);
                    }
                    if (!currentAnalysis) {
                        planGivenUp = true;
                        return;
                    }
                }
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
                analysis.waitFor(*upcoming, waitBudget(std::chrono::seconds(3)), shouldAbort);
                if (analysis.state(*upcoming) == TrackAnalysisCache::State::Pending) {
                    if (realTimeSink && timelinePosition < totalFrames - std::lround((settings.options.minCrossfadeSeconds + 1.0) * sampleRate)) {
                        return;  // could not wait without starving the speakers: look again a little later
                    }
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
            options.earliestStartSeconds = static_cast<double>(timelinePosition) / sampleRate + 0.25;
            options.incomingEarliestEntrySeconds = incomingEntrySeconds;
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
            plannedEnvelope = plan.envelope;
            plannedCorrelationAware = plan.correlationAware;
            plannedBassHandover = plan.bassHandover;
            plannedReport = TransitionReport{};
            plannedReport.valid = true;
            plannedReport.planned = plan.style != TransitionStyle::Legacy;
            plannedReport.label = plan.label;
            plannedReport.summary = plan.summary;
            plannedReport.style = transitionStyleName(plan.style);
            plannedReport.seconds = plan.crossfadeSeconds;
            plannedReport.vocalSafe = plan.vocalSafe;
            plannedReport.beatLocked = plan.beatLocked;
            plannedReport.correlationAware = plan.correlationAware;
            plannedReport.bassHandover = plan.bassHandover;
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
                        if (!current->popFrameBlocking(thrownAway.data(), channelCount_, stopRequested_)) {
                            reached = false;
                            break;
                        }
                        ++framesPlayed;
                        ++position;
                    }
                    if (reached) {
                        log("Skipped a non-music stretch of " + current->path + " (" +
                            describeSeconds(static_cast<double>(jumpTo - here) / sampleRate) + ").");
                        flushBlock();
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
                gotFrame = glideReader.next(outgoingFrame.data(), rate, [&](float* frame) { return current->popFrame(frame, channelCount_); });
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
                gotFrame = current->popFrame(outgoingFrame.data(), channelCount_);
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

            // Loudness: pick up a measurement that has just finished, or a changed setting (every ~23 ms).
            if ((framesPlayed & 1023) == 0) {
                if (loudnessGeneration_.load(std::memory_order_acquire) != seenLoudnessGeneration) {
                    refreshLoudnessSettings();
                    // A new mode or target: the song (and the one fading in) glide to their new gains.
                    if (rules.active) {
                        if (currentLoud) {
                            bool albumUsed = false;
                            const LoudnessGain g = gainFor(current->path, *currentLoud, false, &albumUsed);
                            currentGain = dbToLinear(g.appliedDb);
                            currentLoudKnown = true;
                            publishLoudness(current->path, currentLoud, g, albumUsed, false);
                        } else {
                            currentLoudKnown = false;
                        }
                        nextLoudKnown = false;
                    } else {
                        currentGain = 1.0;
                        nextGain = 1.0;
                        currentLoudKnown = true;
                        publishLoudness(current->path, std::nullopt, LoudnessGain{0.0, 0.0, GainLimit::Off, -120.0}, false, false);
                    }
                }
                if (rules.active && !currentLoudKnown) {
                    currentLoud = lookupLoudness(current->path, smart);
                    if (currentLoud) {
                        bool albumUsed = false;
                        const LoudnessGain g = gainFor(current->path, *currentLoud, true, &albumUsed);
                        currentGain = dbToLinear(g.appliedDb);  // applied gradually: currentGainApplied glides
                        currentLoudKnown = true;
                        publishLoudness(current->path, currentLoud, g, albumUsed, false);
                    }
                }
                if (smart && !currentAnalysis && !planned && !planGivenUp) {
                    currentAnalysis = analysis.get(current->path);
                    if (currentAnalysis && !rules.active && settings.options.matchLoudness) {
                        currentGain = dbToLinear(trackGainDb(*currentAnalysis, settings.options));
                    }
                }
                if (next && rules.active && !nextLoudKnown) {
                    nextLoud = lookupLoudness(next->path, smart);
                    if (nextLoud) {
                        nextLoudGain = gainFor(next->path, *nextLoud, false, &nextAlbumUsed);
                        nextGain = dbToLinear(nextLoudGain.appliedDb);
                        nextLoudKnown = true;
                    }
                }
                // Around a change into a stream the queue is made deep, because opening it may take a while.
                boundaryHold = upcomingIsStream && !triggered ? (totalFrames > 0 && timelineOffsetFrames + framesPlayed >=
                                                                  totalFrames - std::lround(10.0 * sampleRate))
                                                              : (upcomingIsStream && next != nullptr);
            }
            if ((framesPlayed & 1023) == 512 && !prefetch.slot && !triggered && totalFrames > 0) {
                const double lead = prefetchSeconds_.load(std::memory_order_relaxed);
                const double remaining = static_cast<double>(totalFrames - (timelineOffsetFrames + framesPlayed)) / sampleRate;
                const double window = upcomingIsStream ? std::max(lead, 25.0) : lead;
                // The plan (which decides the entry point) is final, or the end is too near to wait for it.
                const bool planFinal = !smart || planned || planGivenUp || remaining < 4.0;
                if (lead > 0.0 && remaining <= window && planFinal) {
                    if (const auto upcoming = peekNextPath()) {
                        const bool usePlanned = planned && plannedPath == *upcoming;
                        const EntryChoice entry = computeEntry(*upcoming, usePlanned);
                        prefetchedStart = entry.seek ? static_cast<double>(entry.frames) / sampleRate : 0.0;
                        prefetchedPath = *upcoming;
                        prefetch.slot = startSlot(*upcoming, prefetchedStart);
                        log("Opening the next song ahead of time: " + *upcoming);
                    }
                }
            }
            if (currentGainApplied != currentGain) {
                currentGainApplied += (currentGain - currentGainApplied) * gainSlew;
                if (std::abs(currentGain - currentGainApplied) < 1e-5) {
                    currentGainApplied = currentGain;
                }
            }
            if (currentGainApplied != 1.0) {
                for (float& sample : outgoingFrame) {
                    sample = static_cast<float>(sample * currentGainApplied);
                }
            }

            if (smart && !triggered && !planned && !planGivenUp && (framesPlayed & 2047) == 1) {
                tryPlan(timelinePosition);
            }

            if (!triggered) {
                // Without a plan: fade so that it ends exactly with the track.
                // (A track of unknown length is never faded, just played out.)
                const long triggerFrame =
                    planned ? plannedTriggerFrame : (totalFrames > 0 ? totalFrames - fallbackFade() : LONG_MAX);

                // Gapless off and no crossfade: let the song play out, and leave a pause before the next one.
                const bool leaveGap = !gapless_.load(std::memory_order_relaxed) && simpleFadeFrames <= 0 && !planned;
                // The next song, opened ahead of time, may not be ready yet (a slow disk or network): keep playing this
                // one a little longer rather than stall the speakers waiting for it.
                const bool holdForNext = prefetch.slot && !slotReady(*prefetch.slot) && totalFrames > 0 &&
                                         totalFrames - timelinePosition > std::lround(0.15 * sampleRate);
                if (timelinePosition >= triggerFrame && !leaveGap && !holdForNext) {
                    triggered = true;

                    if (const auto nextPath = popNextPath()) {
                        const bool usePlan = planned && plannedPath == *nextPath;

                        // Where in the next song it is entered: its first beat when the plan says so, and in any
                        // case after a skipped stretch at its start. A far entry point is reached by seeking the
                        // decoder, so the fade-out is not left waiting while a long intro is read and thrown away.
                        const EntryChoice entry = computeEntry(*nextPath, usePlan);
                        const long entryFrames = entry.frames;
                        const bool seekToEntry = entry.seek;
                        const double startAt = seekToEntry ? static_cast<double>(entryFrames) / sampleRate : 0.0;
                        if (prefetch.slot && prefetchedPath == *nextPath && std::abs(prefetchedStart - startAt) < 1e-6 &&
                            !prefetch.slot->failed) {
                            next = std::move(prefetch.slot);  // already open and decoding: no wait now
                        } else {
                            prefetch.release();               // opened for another song / another entry point
                            next = startSlot(*nextPath, startAt);
                        }
                        nextGain = 1.0;
                        nextGainApplied = 1.0;
                        nextLoud.reset();
                        nextLoudKnown = false;
                        if (smart) {
                            if (planned && !usePlan) {
                                log("The queue changed - using a plain crossfade.");
                            }
                            analysis.request(*nextPath);
                            analysis.waitFor(*nextPath, waitBudget(std::chrono::seconds(2)), shouldAbort);
                            nextAnalysis = analysis.get(*nextPath);
                            if (nextAnalysis && !rules.active && settings.options.matchLoudness) {
                                nextGain = dbToLinear(trackGainDb(*nextAnalysis, settings.options));
                                nextGainApplied = nextGain;
                            }
                        }
                        if (rules.active) {
                            loudCache->request(*nextPath);
                            loudCache->waitFor(*nextPath, waitBudget(std::chrono::seconds(2)), shouldAbort);
                            nextLoud = lookupLoudness(*nextPath, smart);
                            if (nextLoud) {
                                nextLoudGain = gainFor(*nextPath, *nextLoud, false, &nextAlbumUsed);
                                nextGain = dbToLinear(nextLoudGain.appliedDb);
                                nextGainApplied = nextGain;  // known before it is heard: no glide
                                nextLoudKnown = true;
                            }
                        }

                        fadeFrames = std::max(1L, usePlan ? plannedFadeFrames : fallbackFade());
                        if (totalFrames > 0) {
                            // (A change that had to wait for the next song fades in what is left of this one.)
                            fadeFrames = std::min(fadeFrames, std::max(1L, totalFrames - timelinePosition));
                        }
                        skipFrames = entryFrames;
                        if (usePlan && intelligent) {
                            crossfader_.start(static_cast<int>(fadeFrames), plannedEnvelope, plannedCorrelationAware, sampleRate, plannedBassHandover);
                        } else if (intelligent) {
                            crossfader_.start(static_cast<int>(fadeFrames), EnvelopeSpec::smooth(), false, sampleRate);
                        } else {
                            crossfader_.start(static_cast<int>(fadeFrames));
                        }

                        {
                            TransitionReport report;
                            if (usePlan && plannedReport.valid) {
                                report = plannedReport;
                            } else {
                                report.valid = true;
                                report.seconds = static_cast<double>(fadeFrames) / sampleRate;
                                report.style = intelligent ? "Short handoff" : "Crossfade";
                                report.label = std::string(intelligent ? "Short handoff" : "Crossfade") + " \u00B7 " + describeSeconds(report.seconds);
                                report.summary = intelligent ? "No usable analysis for this song change, so a short, careful handoff."
                                                             : "A plain equal-power crossfade.";
                            }
                            std::lock_guard<std::mutex> lock(transitionMutex_);
                            report.sequence = transitionReport_.sequence + 1;
                            transitionReport_ = report;
                        }

                        if (!usePlan) {
                            log((intelligent ? "Short handoff of " : "Crossfade (equal power) of ") +
                                describeSeconds(static_cast<double>(fadeFrames) / sampleRate) + " into " + *nextPath);
                        }

                        // The incoming track becomes the audible one half-way through the fade.
                        while (!stopRequested_ && next->info.sampleRate == 0 && !next->finished) {
                            std::this_thread::sleep_for(std::chrono::milliseconds(1));
                        }
                        if (next->info.sampleRate > 0) {
                            flushBlock();
                            addMarker(framesPushed_.load() + static_cast<std::uint64_t>(fadeFrames / 2), *nextPath,
                                      static_cast<double>(next->info.sampleRate), next->info.durationSeconds,
                                      skipFrames + fadeFrames / 2, true);
                            nextMarkerAdded = true;
                        }

                        // Enter the incoming track on its first beat: discard its lead-in (unless the decoder
                        // already started there).
                        for (long i = 0; !seekToEntry && i < skipFrames && !stopRequested_; ++i) {
                            if (!next->popFrameBlocking(incomingFrame.data(), channelCount_, stopRequested_)) {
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
                          return next->popFrameBlocking(frame, channelCount_, stopRequested_);
                      })
                    : next->popFrameBlocking(incomingFrame.data(), channelCount_, stopRequested_);
                if (nextGainApplied != nextGain) {
                    nextGainApplied += (nextGain - nextGainApplied) * gainSlew;
                    if (std::abs(nextGain - nextGainApplied) < 1e-5) {
                        nextGainApplied = nextGain;
                    }
                }
                if (!gotIncoming) {
                    std::fill(incomingFrame.begin(), incomingFrame.end(), 0.0f);
                } else if (nextGainApplied != 1.0) {
                    for (float& sample : incomingFrame) {
                        sample = static_cast<float>(sample * nextGainApplied);
                    }
                }
                crossfader_.processFrame(outgoingFrame.data(), incomingFrame.data(), blended.data(), channelCount_);
                finalFrame = blended.data();
            }

            // Collect the finished frame. Every 512 frames the block goes through the DSP chain (headroom preamp,
            // equalizer, bass, crossfeed, plugins, mono, true-peak limiter) and into the output queue as ONE
            // push: no per-frame filter calls and no per-sample atomics.
            std::copy(finalFrame, finalFrame + channelCount_,
                      block.begin() + static_cast<std::ptrdiff_t>(blockFill) * channelCount_);
            if (++blockFill == kBlockFrames && !flushBlock()) {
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
            currentGainApplied = nextGainApplied;  // the glide carries on: no jump at the handoff
            currentLoud = nextLoud;
            currentLoudKnown = nextLoudKnown || !rules.active;
            if (rules.active && nextLoud) {
                bool albumUsed = false;
                const LoudnessGain g = gainFor(current->path, *nextLoud, true, &albumUsed);
                publishLoudness(current->path, nextLoud, g, albumUsed, false);
            } else if (rules.active) {
                publishLoudness(current->path, std::nullopt, LoudnessGain{0.0, 0.0, GainLimit::NoMeasurement, -120.0}, false, true);
            } else {
                publishLoudness(current->path, std::nullopt, LoudnessGain{0.0, 0.0, GainLimit::Off, -120.0}, false, false);
            }
            analysisResolved = true;
            markerAlreadyAdded = nextMarkerAdded;
        } else {
            auto nextPath = popNextPath();
            if (nextPath && !gapless_.load(std::memory_order_relaxed) && simpleFadeFrames <= 0) {
                const long gapFrames = std::lround(kTrackGapSeconds * sampleRate);
                for (long i = 0; i < gapFrames && !controlPending() && !stopRequested_; ++i) {
                    std::fill_n(block.begin() + static_cast<std::ptrdiff_t>(blockFill) * channelCount_, channelCount_, 0.0f);
                    if (++blockFill == kBlockFrames && !flushBlock()) break;
                }
            }
            glideReader.stop();
            if (nextPath && prefetch.slot && prefetchedPath == *nextPath && prefetchedStart == 0.0 && !prefetch.slot->failed) {
                current = std::move(prefetch.slot);  // opened ahead of time: playing it needs no wait
            } else {
                prefetch.release();
                current = nextPath ? startSlot(*nextPath) : nullptr;
            }
            timelineOffsetFrames = 0;
            analysisResolved = false;
        }
    }

    if (current && current->thread.joinable()) {
        current->cancelled = true;
        current->thread.join();
    }

    // The queue ran out (not a stop or a seek): the last frames are still collected in the block, and the limiter
    // holds a few milliseconds of lookahead. Let both out, then tell the sink the stream is over.
    if (!stopRequested_ && !controlPending()) {
        if (flushBlock()) {
            blockFill = static_cast<int>(std::min<std::size_t>(dsp_.latencyFrames(), kBlockFrames));
            std::fill(block.begin(), block.begin() + static_cast<std::ptrdiff_t>(blockFill) * channelCount_, 0.0f);
            flushBlock();
        }
        sink_->setStreaming(false);
    }
}

} // namespace lyric::core
