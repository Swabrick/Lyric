#pragma once

#include "Lyric/core/AudioDeviceInfo.hpp"
#include "Lyric/core/RingBuffer.hpp"

#include <string>

namespace lyric::core {

/// Where AudioEngine sends its finished audio. In the real app that is the
/// sound card (see AudioOutput); in tests it is a fake that just records
/// the samples, so the engine's mixing and transition logic can be tested
/// without any audio hardware.
class IAudioSink {
public:
    virtual ~IAudioSink() = default;

    /// Begins consuming interleaved float samples from `source` (which
    /// outlives the sink's running period). Returns false on failure.
    virtual bool start(RingBuffer<float>& source, int sampleRate, int channelCount) = 0;

    /// Stops consuming. Safe to call even if start() was never called.
    virtual void stop() = 0;

    // ---- Transport hooks (optional; the defaults do nothing) ----
    //
    // The engine keeps several seconds of audio queued in the ring buffer,
    // so these MUST act on the consuming side to feel instant: muting or
    // pausing at the engine would only be heard seconds later.

    /// While paused the sink outputs silence and does NOT consume samples,
    /// so playback resumes exactly where it stopped.
    virtual void setPaused(bool /*paused*/) {}

    /// Linear output gain, 0.0 (silent) to 1.0 (unchanged). Should ramp
    /// smoothly rather than jump, to avoid audible clicks.
    virtual void setVolume(float /*linearGain*/) {}

    /// Drops every sample currently queued in the source ring buffer, and
    /// returns only once that is done. The engine calls it from its own
    /// (producer) thread while it is NOT pushing, so the consumer can simply
    /// pop until empty. Works while paused. Used by seeking and track skips.
    virtual void discardBuffered() {}

    /// The engine tells the sink whether it is currently expected to be producing audio (false while draining the
    /// last of the queue, after stop): only then does an empty buffer count as an underrun.
    virtual void setStreaming(bool /*streaming*/) {}

    /// Chooses the output device (empty = the system default). Takes effect at once when the sink is playing, and
    /// is remembered for the next start otherwise. Returns false (and keeps the working route) when it fails or
    /// when this sink has no devices.
    virtual bool selectDevice(const std::string& /*opaqueId*/) { return false; }

    /// True for a sink that plays in real time (a sound device). The engine only lets itself wait on slow work
    /// (analysis, opening a stream) for as long as the audio already queued can cover; a faster-than-real-time sink
    /// (tests, offline rendering) has nothing to underrun, so there it may wait as long as it likes.
    virtual bool isRealTime() const { return false; }

    /// What the open route negotiated (default: nothing open).
    virtual AudioRouteInfo route() const { return {}; }
};

} // namespace lyric::core
