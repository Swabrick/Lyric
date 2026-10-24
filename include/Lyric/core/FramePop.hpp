#pragma once

#include "Lyric/core/RingBuffer.hpp"

namespace lyric::core {

/// Pops exactly one frame (`channelCount` samples) off `buffer`, or nothing.
///
/// Returns false WITHOUT consuming anything unless the whole frame is already
/// there. The decoder thread pushes samples one at a time, so "the first sample
/// is available" does not mean "the frame is": taking the left sample and
/// finding the right one missing would leave the buffer half a frame out of step
/// for the rest of the track (left and right swapped). Only the consumer calls
/// this, and the number of samples can only grow underneath it, so checking
/// size() first is safe.
inline bool popFrame(RingBuffer<float>& buffer, float* outFrame, int channelCount) {
    if (channelCount <= 0 || buffer.size() < static_cast<std::size_t>(channelCount)) {
        return false;
    }
    for (int ch = 0; ch < channelCount; ++ch) {
        if (!buffer.pop(outFrame[ch])) {
            return false;  // cannot happen after the size check; never reached with a partial frame
        }
    }
    return true;
}

} // namespace lyric::core
