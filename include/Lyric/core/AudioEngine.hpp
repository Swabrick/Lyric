#pragma once

#include "Lyric/core/AudioOutput.hpp"
#include "Lyric/core/BS2B.hpp"
#include "Lyric/core/Crossfader.hpp"
#include "Lyric/core/Equalizer.hpp"
#include "Lyric/core/RingBuffer.hpp"

#include <atomic>
#include <cstddef>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

namespace lyric::core {

/// Plays a queue of audio files back to back through the full Module 1
/// pipeline: FFmpeg decode -> equal-power crossfade blend -> Equalizer ->
/// BS2B crossfeed -> miniaudio output.
///
/// Once fewer than `crossfadeDurationSeconds()` worth of frames remain in
/// the currently playing track, the next queued track starts decoding
/// concurrently on its own thread, and the final stretch of audio is a
/// real blend of the outgoing track's tail and the incoming track's head
/// - not just a hard cut. EQ and BS2B run once, on the already-blended
/// signal, so there's only ever one shared filter instance touched by one
/// thread at a time (no risk of two tracks fighting over the same filter
/// state).
///
/// KNOWN LIMITATION: all queued tracks are expected to share the sample
/// rate/channel count passed to prepare() - there's no per-track
/// resampling or channel remapping yet.
class AudioEngine {
public:
    AudioEngine();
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
    /// Defaults to 3.0s. Changing this mid-playback only affects the NEXT
    /// transition, not one already in progress.
    void setCrossfadeDuration(double seconds);

    // ---- DSP controls - thin pass-throughs to the internal chain ----
    void setEqBandGain(int bandIndex, double gainDb);
    void setBs2bPreset(BS2B::Preset preset);

private:
    void runEngineThread();

    static constexpr std::size_t kOutputBufferCapacity = 480000; // ~5s stereo @ 48kHz

    double sampleRate_ = 48000.0;
    int channelCount_ = 2;
    bool prepared_ = false;
    double crossfadeDurationSeconds_ = 3.0;

    Equalizer eq_;
    BS2B bs2b_;
    Crossfader crossfader_;
    RingBuffer<float> outputBuffer_;
    AudioOutput output_;

    std::mutex queueMutex_;
    std::deque<std::string> queue_;

    std::thread engineThread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stopRequested_{false};
};

} // namespace lyric::core
