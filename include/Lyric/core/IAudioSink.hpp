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
};

} // namespace lyric::core
