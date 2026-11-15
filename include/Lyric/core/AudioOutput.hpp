#pragma once

#include "Lyric/core/AudioDeviceInfo.hpp"
#include "Lyric/core/RingBuffer.hpp"

#include <string>

namespace lyric::core {

// Defined only in AudioOutput.cpp. Deliberately NOT a nested type of
// AudioOutput (e.g. AudioOutput::Impl) - miniaudio's C callback has to be a
// plain function, not a class member, and a plain function can't reach a
// private nested type even from within the same file. Keeping this as a
// free-standing forward-declared type sidesteps that entirely.
class AudioOutputImpl;

/// The real sound device (miniaudio). The data callback only moves samples out of the ring buffer in bulk,
/// applies the volume ramp and counts starvation: it never allocates, locks or calls into Qt.
///
/// stop() only PARKS the device (it keeps the opened route), so starting playback again - the common case, e.g.
/// after the queue ended - does not pay for opening the device a second time. close() (and the destructor)
/// release it.
class AudioOutput {
public:
    AudioOutput();
    ~AudioOutput();

    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    bool start(RingBuffer<float>& source, int sampleRate, int channelCount);

    /// Stops the stream; the opened device is kept for a quick restart.
    void stop();
    /// Releases the device.
    void close();

    void setPaused(bool paused);
    void setVolume(float linearGain);
    void discardBuffered();
    void setStreaming(bool streaming);

    /// The device to open (empty = system default). While a device is open it is switched safely: the new one is
    /// opened and checked first, the old one kept until the new one runs, and the old one restored on failure.
    bool selectDevice(const std::string& opaqueId);

    AudioRouteInfo route() const;

    /// Tests only: use miniaudio's silent null backend instead of a real device.
    void useNullBackendForTesting(bool on);

private:
    AudioOutputImpl* impl_;
};

} // namespace lyric::core
