#include "Lyric/core/Crossfader.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lyric::core {

void Crossfader::start(int durationSamples) {
    durationSamples_ = std::max(1, durationSamples); // avoid divide-by-zero below
    elapsedSamples_ = 0;
}

void Crossfader::reset() {
    durationSamples_ = 0;
    elapsedSamples_ = 0;
}

bool Crossfader::isActive() const {
    return durationSamples_ > 0 && elapsedSamples_ < durationSamples_;
}

int Crossfader::remainingSamples() const {
    return std::max(0, durationSamples_ - elapsedSamples_);
}

void Crossfader::currentGains(float& outgoingGain, float& incomingGain) const {
    const double t = durationSamples_ > 0
        ? static_cast<double>(elapsedSamples_) / static_cast<double>(durationSamples_)
        : 1.0;
    const double clampedT = std::clamp(t, 0.0, 1.0);

    // Equal-power curve: cos/sin quarter-wave, so gain_out^2 + gain_in^2
    // == 1.0 at every point through the fade, not just the endpoints.
    outgoingGain = static_cast<float>(std::cos(clampedT * std::numbers::pi / 2.0));
    incomingGain = static_cast<float>(std::sin(clampedT * std::numbers::pi / 2.0));
}

void Crossfader::processFrame(const float* outgoingFrame, const float* incomingFrame,
                               float* out, int channelCount) {
    float outgoingGain = 0.0f;
    float incomingGain = 0.0f;
    currentGains(outgoingGain, incomingGain);

    for (int ch = 0; ch < channelCount; ++ch) {
        out[ch] = outgoingFrame[ch] * outgoingGain + incomingFrame[ch] * incomingGain;
    }

    if (elapsedSamples_ < durationSamples_) {
        ++elapsedSamples_;
    }
}

} // namespace lyric::core
