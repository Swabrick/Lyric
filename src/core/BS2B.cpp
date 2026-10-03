#include "Lyric/core/BS2B.hpp"

#include <cmath>
#include <numbers>

namespace lyric::core {

void BS2B::prepare(double sampleRate, Preset preset) {
    double cutoffHz = 650.0;
    double amount = 0.45; // fraction of the OTHER channel's low end blended in

    switch (preset) {
        case Preset::Weak:
            cutoffHz = 700.0;
            amount = 0.30;
            break;
        case Preset::Normal:
            cutoffHz = 650.0;
            amount = 0.45;
            break;
        case Preset::Strong:
            cutoffHz = 450.0;
            amount = 0.60;
            break;
    }

    // Standard one-pole (RC) lowpass coefficient derivation.
    lowpassCoefficient_ = 1.0 - std::exp(-2.0 * std::numbers::pi * cutoffHz / sampleRate);
    crossfeedAmount_ = amount;

    leftLowpassState_ = 0.0;
    rightLowpassState_ = 0.0;
}

void BS2B::process(float* interleaved, int sampleCount) {
    for (int i = 0; i < sampleCount; ++i) {
        const double left = interleaved[i * 2];
        const double right = interleaved[i * 2 + 1];

        // Advance the one-pole lowpass for each channel.
        leftLowpassState_ += lowpassCoefficient_ * (left - leftLowpassState_);
        rightLowpassState_ += lowpassCoefficient_ * (right - rightLowpassState_);

        const double leftLow = leftLowpassState_;
        const double rightLow = rightLowpassState_;
        const double leftHigh = left - leftLow;
        const double rightHigh = right - rightLow;

        // Blend each channel's own low end with a portion of the OTHER
        // channel's low end, then recombine with the untouched highs.
        const double leftOut = leftHigh + leftLow * (1.0 - crossfeedAmount_) + rightLow * crossfeedAmount_;
        const double rightOut = rightHigh + rightLow * (1.0 - crossfeedAmount_) + leftLow * crossfeedAmount_;

        interleaved[i * 2] = static_cast<float>(leftOut);
        interleaved[i * 2 + 1] = static_cast<float>(rightOut);
    }
}

} // namespace lyric::core
