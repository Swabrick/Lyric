#pragma once

#include "Lyric/core/RingBuffer.hpp"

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
};

} // namespace lyric::core
