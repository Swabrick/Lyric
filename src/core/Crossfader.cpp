#include "Lyric/core/Crossfader.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lyric::core {

void Crossfader::start(int durationSamples) {
    durationSamples_ = std::max(1, durationSamples); // avoid divide-by-zero below
    elapsedSamples_ = 0;
}

void Crossfader::start(int durationSamples, const EnvelopeSpec& envelope, bool correlationAware, double sampleRate,
                       bool bassHandover) {
    start(durationSamples);
    envelope_ = envelope;
    correlationAware_ = correlationAware;
    bassHandover_ = bassHandover;
    lowCoef_ = 1.0 - std::exp(-2.0 * std::numbers::pi * 140.0 / std::max(1000.0, sampleRate));
    std::fill(std::begin(lowOut_), std::end(lowOut_), 0.0);
    std::fill(std::begin(lowIn_), std::end(lowIn_), 0.0);
    statWeight_ = 1.0 - std::exp(-1.0 / (0.060 * std::max(1000.0, sampleRate)));   // ~60 ms
    sumOut_ = sumIn_ = sumCross_ = 0.0;
    rho_ = 0.0;
}

void Crossfader::reset() {
    durationSamples_ = 0;
    elapsedSamples_ = 0;
    envelope_ = EnvelopeSpec::equalPower();
    correlationAware_ = false;
    bassHandover_ = false;
    sumOut_ = sumIn_ = sumCross_ = 0.0;
    rho_ = 0.0;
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

    // The default envelope is the equal-power curve: cos/sin quarter-wave, so gain_out^2 + gain_in^2 == 1.0 at
    // every point through the fade, not just the endpoints.
    const EnvelopeGains g = evaluateEnvelope(envelope_, clampedT);
    outgoingGain = g.outgoing;
    incomingGain = g.incoming;
}

void Crossfader::processFrame(const float* outgoingFrame, const float* incomingFrame,
                               float* out, int channelCount) {
    float outgoingGain = 0.0f;
    float incomingGain = 0.0f;
    currentGains(outgoingGain, incomingGain);

    if (correlationAware_) {
        // How alike are the two songs right now? A running (about 60 ms) normalised cross-correlation of the raw
        // inputs, smoothed again, positive part only (opposite phase is not something to compensate for).
        double o2 = 0.0, i2 = 0.0, oi = 0.0;
        for (int ch = 0; ch < channelCount; ++ch) {
            o2 += static_cast<double>(outgoingFrame[ch]) * outgoingFrame[ch];
            i2 += static_cast<double>(incomingFrame[ch]) * incomingFrame[ch];
            oi += static_cast<double>(outgoingFrame[ch]) * incomingFrame[ch];
        }
        sumOut_ += statWeight_ * (o2 - sumOut_);
        sumIn_ += statWeight_ * (i2 - sumIn_);
        sumCross_ += statWeight_ * (oi - sumCross_);
        double target = 0.0;
        if (sumOut_ > 1e-8 && sumIn_ > 1e-8) {
            target = std::clamp(sumCross_ / std::sqrt(sumOut_ * sumIn_), 0.0, 1.0);
        }
        rho_ += (target - rho_) * 0.002;   // a further ~0.5 s of smoothing at 48 kHz: the law must not wobble
        const EnvelopeGains fixed = correlationCompensated({outgoingGain, incomingGain}, rho_);
        outgoingGain = fixed.outgoing;
        incomingGain = fixed.incoming;
    }

    if (bassHandover_ && channelCount <= kMaxChannels) {
        // Split each song at ~140 Hz (a one-pole low-pass; the rest is the difference, so low + high is the song
        // exactly). The highs follow the envelope; the lows are swapped around the middle of the fade.
        const double t = durationSamples_ > 0 ? std::clamp(static_cast<double>(elapsedSamples_) / durationSamples_, 0.0, 1.0) : 1.0;
        const double u = std::clamp((t - 0.35) / 0.30, 0.0, 1.0);
        const float swap = static_cast<float>(u * u * (3.0 - 2.0 * u));   // 0 -> the outgoing bass, 1 -> the incoming bass
        for (int ch = 0; ch < channelCount; ++ch) {
            lowOut_[ch] += lowCoef_ * (static_cast<double>(outgoingFrame[ch]) - lowOut_[ch]);
            lowIn_[ch] += lowCoef_ * (static_cast<double>(incomingFrame[ch]) - lowIn_[ch]);
            const float lo = static_cast<float>(lowOut_[ch]);
            const float li = static_cast<float>(lowIn_[ch]);
            const float highOut = outgoingFrame[ch] - lo;
            const float highIn = incomingFrame[ch] - li;
            out[ch] = highOut * outgoingGain + highIn * incomingGain + lo * (1.0f - swap) + li * swap;
        }
    } else {
        for (int ch = 0; ch < channelCount; ++ch) {
            out[ch] = outgoingFrame[ch] * outgoingGain + incomingFrame[ch] * incomingGain;
        }
    }

    if (elapsedSamples_ < durationSamples_) {
        ++elapsedSamples_;
    }
}

} // namespace lyric::core
