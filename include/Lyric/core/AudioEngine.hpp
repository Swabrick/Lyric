#pragma once

#include "Lyric/core/AudioOutput.hpp"
#include "Lyric/core/BS2B.hpp"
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
/// pipeline: FFmpeg decode -> Equalizer -> BS2B crossfeed -> miniaudio
/// output. This first version plays tracks SEQUENTIALLY, one after
/// another, with no deliberate overlap - real crossfade blending between
/// tracks is a planned follow-up once this simpler version is proven
/// solid.
///
/// Despite having no explicit crossfade yet, playback between queued
/// tracks is still gap-free: every track's processed samples are pushed
/// into the SAME continuous output buffer, so no silence gets inserted
/// between them - there's just no deliberate blend/overlap either.
///
/// KNOWN LIMITATION: all queued tracks are expected to share the sample
/// rate/channel count passed to prepare() - there's no per-track
/// resampling or channel remapping yet. That's planned alongside the real
/// crossfade engine, which needs tracks on a common format anyway in
/// order to blend them.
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

    /// Removes every not-yet-played track from the queue. Does not affect
    /// whatever is currently playing.
    void clearQueue();

    /// Starts playback: opens the output device and begins working
    /// through the queue on a dedicated engine thread. Returns false if
    /// prepare() hasn't been called yet, or the output device fails to
    /// open.
    bool start();

    /// Stops playback as soon as possible - does NOT wait for the
    /// current track to finish decoding, thanks to AudioDecoder's
    /// cancellation hook - and closes the output device. Safe to call
    /// even if start() was never called.
    void stop();

    /// True while the engine thread is actively running (whether or not
    /// it's between tracks right now).
    bool isRunning() const;

    // ---- DSP controls - thin pass-throughs to the internal chain ----
    void setEqBandGain(int bandIndex, double gainDb);
    void setBs2bPreset(BS2B::Preset preset);

private:
    void runEngineThread();

    static constexpr std::size_t kOutputBufferCapacity = 480000; // ~5s stereo @ 48kHz

    double sampleRate_ = 48000.0;
    int channelCount_ = 2;
    bool prepared_ = false;

    Equalizer eq_;
    BS2B bs2b_;
    RingBuffer<float> outputBuffer_;
    AudioOutput output_;

    std::mutex queueMutex_;
    std::deque<std::string> queue_;

    std::thread engineThread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stopRequested_{false};
};

} // namespace lyric::core
