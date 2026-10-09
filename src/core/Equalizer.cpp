#include "Lyric/core/Equalizer.hpp"

#include <cmath>
#include <numbers>

namespace lyric::core {

namespace {

// Standard ISO-ish center frequencies for a 10-band graphic/parametric EQ.
constexpr std::array<double, Equalizer::kBandCount> kCenterFrequencies = {
    31.0, 62.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0
};

// Fixed Q (bandwidth) per band - a reasonable middle ground between narrow
// ("surgical") and wide ("musical") bands. Could be exposed per-band later
// if a use case needs it; not needed yet.
constexpr double kQ = 1.41; // ~ 1/sqrt(2), a common default

} // namespace

// Peaking EQ coefficients, from the RBJ Audio EQ Cookbook:
// https://www.w3.org/papers/webaudio-cookbook/audio-eq-cookbook.html
void Equalizer::BiquadState::setPeaking(double sampleRate, double centerFrequencyHz, double q, double gainDb) {
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * std::numbers::pi * centerFrequencyHz / sampleRate;
    const double cosw0 = std::cos(w0);
    const double sinw0 = std::sin(w0);
    const double alpha = sinw0 / (2.0 * q);

    const double a0 = 1.0 + alpha / A;
    b0 = (1.0 + alpha * A) / a0;
    b1 = (-2.0 * cosw0) / a0;
    b2 = (1.0 - alpha * A) / a0;
    a1 = (-2.0 * cosw0) / a0;
    a2 = (1.0 - alpha / A) / a0;
}

void Equalizer::BiquadState::setBypass() {
    b0 = 1.0;
    b1 = b2 = a1 = a2 = 0.0;
    reset();
}

void Equalizer::BiquadState::reset() {
    x1 = x2 = y1 = y2 = 0.0;
}

float Equalizer::BiquadState::process(float input) {
    const double x0 = static_cast<double>(input);
    const double y0 = b0 * x0 + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;

    x2 = x1;
    x1 = x0;
    y2 = y1;
    y1 = y0;

    return static_cast<float>(y0);
}

void Equalizer::prepare(double sampleRate, int channelCount) {
    sampleRate_ = sampleRate;
    channelCount_ = channelCount;
    channelFilters_.assign(static_cast<std::size_t>(channelCount), {});

    for (int band = 0; band < kBandCount; ++band) {
        rebuildBand(band);
    }
}

void Equalizer::setBandGain(int bandIndex, double gainDb) {
    gainsDb_[static_cast<std::size_t>(bandIndex)] = gainDb;
    rebuildBand(bandIndex);
}

double Equalizer::bandGain(int bandIndex) const {
    return gainsDb_[static_cast<std::size_t>(bandIndex)];
}

double Equalizer::bandCenterFrequency(int bandIndex) const {
    return kCenterFrequencies[static_cast<std::size_t>(bandIndex)];
}

void Equalizer::rebuildBand(int bandIndex) {
    const double freq = kCenterFrequencies[static_cast<std::size_t>(bandIndex)];
    const double gain = gainsDb_[static_cast<std::size_t>(bandIndex)];

    // A band at or near half the sample rate can't be built: the filter
    // formulas assume the centre frequency is well below Nyquist, and above
    // it they produce an UNSTABLE filter whose output explodes to NaN (heard
    // as silence). That happens for the 8 kHz and 16 kHz bands on files below
    // about 32 kHz (22.05 kHz music, 8-16 kHz voice recordings). Such a band
    // has nothing to adjust anyway, so it is bypassed.
    const bool representable = freq < 0.45 * sampleRate_;

    for (auto& bands : channelFilters_) {
        auto& filter = bands[static_cast<std::size_t>(bandIndex)];
        if (representable) {
            filter.setPeaking(sampleRate_, freq, kQ, gain);
        } else {
            filter.setBypass();
        }
    }
}

void Equalizer::process(float* interleaved, int sampleCount) {
    for (int i = 0; i < sampleCount; ++i) {
        for (int ch = 0; ch < channelCount_; ++ch) {
            float sample = interleaved[i * channelCount_ + ch];
            for (int band = 0; band < kBandCount; ++band) {
                sample = channelFilters_[static_cast<std::size_t>(ch)][static_cast<std::size_t>(band)].process(sample);
            }
            interleaved[i * channelCount_ + ch] = sample;
        }
    }
}

} // namespace lyric::core
