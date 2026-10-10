#pragma once

#include "Lyric/core/RingBuffer.hpp"

namespace lyric::core {

// Defined only in AudioOutput.cpp. Deliberately NOT a nested type of
// AudioOutput (e.g. AudioOutput::Impl) - miniaudio's C callback has to be a
// plain function, not a class member, and a plain function can't reach a
// private nested type even from within the same file. Keeping this as a
// free-standing forward-declared type sidesteps that entirely.
class AudioOutputImpl;

/// Pulls interleaved float32 samples out of a RingBuffer<float> and sends
/// them to the OS audio device (WASAPI on Windows, via miniaudio).
///
/// The RingBuffer is the single point of contact between this class and
/// whatever is producing samples (currently: AudioDecoder, running on a
/// dedicated decode thread). If the buffer runs dry, AudioOutput fills the
/// gap with silence rather than blocking - blocking inside an audio
/// callback causes audible glitches, so an underrun becomes a brief silent
/// gap instead of a stutter or crash.
class AudioOutput {
public:
    AudioOutput();
    ~AudioOutput();

    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    /// Opens the default playback device at the given format and starts
    /// playback immediately, pulling from `source`. Returns false on
    /// failure. `source` must outlive this AudioOutput.
    bool start(RingBuffer<float>& source, int sampleRate, int channelCount);

    /// Stops playback and closes the device. Safe to call even if start()
    /// was never called, or already failed.
    void stop();

    /// See IAudioSink: pause, volume and queue-flush act inside the audio
    /// callback, so they take effect within one device buffer.
    void setPaused(bool paused);
    void setVolume(float linearGain);
    void discardBuffered();

private:
    AudioOutputImpl* impl_;
};

} // namespace lyric::core
