#pragma once

#include "Lyric/core/BS2B.hpp"
#include "Lyric/core/Crossfader.hpp"
#include "Lyric/core/Equalizer.hpp"
#include "Lyric/core/IAudioSink.hpp"
#include "Lyric/core/RingBuffer.hpp"
#include "Lyric/core/TrackAnalysisCache.hpp"
#include "Lyric/core/TransitionPlanner.hpp"

#include <atomic>
#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace lyric::core {

/// How AudioEngine moves from one queued track to the next.
enum class TransitionMode {
    /// Fixed-length equal-power crossfade that ends exactly when the
    /// outgoing track does. No analysis, no waiting; the original behaviour.
    SimpleCrossfade,

    /// Each track is analysed in the background (loudness, tempo, key) and
    /// every boundary is planned by TransitionPlanner: tracks are brought to
    /// the same loudness, and when the tempos match the fade is a whole
    /// number of beats that starts on a beat of the outgoing track, with the
    /// incoming track entering on its first beat. If analysis isn't
    /// available in time the engine falls back to SimpleCrossfade for that
    /// boundary. The FIRST track of a run waits for its own analysis (about
    /// a second or two) before playback starts, so its loudness is right
    /// from the first note.
    Smart,
};

/// Plays a queue of audio files back to back through the full Module 1
/// pipeline: FFmpeg decode -> loudness gain -> equal-power crossfade blend
/// -> Equalizer -> BS2B crossfeed -> output.
///
/// During a transition the next track decodes concurrently on its own
/// thread, and the overlap is a real blend of the outgoing track's tail and
/// the incoming track's head - not a hard cut. EQ and BS2B run once, on the
/// already-blended signal, so only one thread ever touches the shared
/// filter state.
///
/// KNOWN LIMITATION: all queued tracks are expected to share the sample
/// rate/channel count passed to prepare() - there's no per-track
/// resampling or channel remapping yet.
class AudioEngine {
public:
    /// Plays through the default sound device.
    AudioEngine();

    /// Plays through a custom sink (used by tests).
    explicit AudioEngine(std::unique_ptr<IAudioSink> sink);

    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    /// Must be called once before start(). Configures the DSP chain and
    /// output device for this sample rate/channel count. Fails (returns
    /// false) if called while already running.
    bool prepare(double sampleRate, int channelCount);

    /// Adds a track to the end of the playback queue. Safe to call before
    /// or during playback.
    void enqueue(const std::string& path);

    /// Removes every not-yet-started track from the queue. Does not
    /// affect whatever is currently playing or already-started crossfade.
    void clearQueue();

    /// Starts playback: opens the output device and begins working
    /// through the queue on a dedicated engine thread. Returns false if
    /// prepare() hasn't been called yet, or the output device fails to
    /// open.
    bool start();

    /// Stops playback as soon as possible - does not wait for in-flight
    /// decoding to finish, thanks to AudioDecoder's cancellation hook -
    /// and closes the output device. Safe to call even if start() was
    /// never called.
    void stop();

    /// True while the engine thread is actively running.
    bool isRunning() const;

    /// How many seconds of overlap to blend between consecutive tracks.
    /// Defaults to 3.0s. In Smart mode this is the PREFERRED length - the
    /// planner may adjust it to fit the beat grid or shorten it for
    /// clashing keys. Changing this mid-playback only affects the NEXT
    /// transition, not one already in progress.
    void setCrossfadeDuration(double seconds);

    /// Chooses how transitions are made. Defaults to SimpleCrossfade.
    /// Takes effect from the next track that starts.
    void setTransitionMode(TransitionMode mode);

    /// Tunes Smart mode (target loudness, tempo tolerance, ...). The
    /// preferredCrossfadeSeconds field is ignored: use setCrossfadeDuration().
    void setTransitionOptions(const TransitionOptions& options);

    /// Lets the caller supply the cache Smart mode uses for track analysis.
    /// Pre-analysing tracks into a cache before (or while) playing makes
    /// their plans available instantly, and the same cache can be shared
    /// with a UI that wants to show BPM/key/loudness. Without this the
    /// engine creates a private cache for each run. Takes effect at the
    /// next start().
    void setAnalysisCache(std::shared_ptr<TrackAnalysisCache> cache);

    /// Receives short human-readable lines about what the engine decided
    /// ("Plan: 8B -> 9B ..."). Called on the engine thread; keep it quick.
    void setTransitionLogger(std::function<void(const std::string&)> logger);

    /// DEVELOPMENT AID until real seeking exists (Module 5): the first
    /// track of the next start() begins this many seconds in, so a
    /// transition can be heard without sitting through a whole song. The
    /// skipped audio is decoded and discarded, which is very fast.
    void setFirstTrackStartOffset(double seconds);

    // ---- DSP controls - thin pass-throughs to the internal chain ----
    void setEqBandGain(int bandIndex, double gainDb);
    void setBs2bPreset(BS2B::Preset preset);

private:
    void runEngineThread();
    void playQueue();

    static constexpr std::size_t kOutputBufferCapacity = 480000; // ~5s stereo @ 48kHz

    double sampleRate_ = 48000.0;
    int channelCount_ = 2;
    bool prepared_ = false;

    // Settings that can change while playing; always accessed under settingsMutex_.
    std::mutex settingsMutex_;
    double crossfadeDurationSeconds_ = 3.0;
    TransitionMode transitionMode_ = TransitionMode::SimpleCrossfade;
    TransitionOptions transitionOptions_;
    std::function<void(const std::string&)> transitionLogger_;
    double firstTrackStartOffsetSeconds_ = 0.0;
    std::shared_ptr<TrackAnalysisCache> sharedAnalysisCache_;

    Equalizer eq_;
    BS2B bs2b_;
    Crossfader crossfader_;
    RingBuffer<float> outputBuffer_;
    std::unique_ptr<IAudioSink> sink_;

    std::mutex queueMutex_;
    std::deque<std::string> queue_;

    std::thread engineThread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stopRequested_{false};
};

} // namespace lyric::core
