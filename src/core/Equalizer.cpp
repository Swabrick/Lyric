#include "Lyric/core/Equalizer.hpp"

#include <cmath>

namespace lyric::core {

namespace {

// Standard ISO-ish center frequencies for a 10-band graphic/parametric EQ.
constexpr std::array<double, Equalizer::kBandCount> kCenterFrequencies = {
    31.0, 62.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0
};

// Fixed Q (bandwidth) per band - a reasonable middle ground between narrow ("surgical") and wide ("musical").
constexpr double kQ = 1.41; // ~ 1/sqrt(2), a common default

} // namespace

void Equalizer::prepare(double sampleRate, int channelCount) {
    sampleRate_ = sampleRate;
    channelCount_ = channelCount;
    states_.assign(static_cast<std::size_t>(channelCount), {});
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
    const auto b = static_cast<std::size_t>(bandIndex);
    const double freq = kCenterFrequencies[b];
    const double gain = gainsDb_[b];

    // A band at or near half the sample rate can't be built: the filter formulas assume the centre frequency is
    // well below Nyquist, and above it they produce an UNSTABLE filter whose output explodes to NaN (heard as
    // silence). That happens for the 8 kHz and 16 kHz bands on files below about 32 kHz (22.05 kHz music, 8-16 kHz
    // voice recordings). Such a band has nothing to adjust anyway, so it is bypassed.
    const bool representable = freq < 0.45 * sampleRate_;
    coeffs_[b] = representable ? BiquadCoeffs::peaking(sampleRate_, freq, kQ, gain) : BiquadCoeffs::identity();
    if (coeffs_[b].isIdentity()) {
        for (auto& channel : states_) {
            channel[b].reset();  // a flat band forgets: nothing can leak out of it when it is next used
        }
    }
}

bool Equalizer::isFlat() const {
    for (const BiquadCoeffs& c : coeffs_) {
        if (!c.isIdentity()) {
            return false;
        }
    }
    return true;
}

void Equalizer::process(float* interleaved, int sampleCount) {
    if (sampleCount <= 0) {
        return;
    }
    for (int band = 0; band < kBandCount; ++band) {
        const BiquadCoeffs& c = coeffs_[static_cast<std::size_t>(band)];
        if (c.isIdentity()) {
            continue;
        }
        for (int ch = 0; ch < channelCount_; ++ch) {
            states_[static_cast<std::size_t>(ch)][static_cast<std::size_t>(band)].run(c, interleaved + ch, sampleCount,
                                                                                    channelCount_);
        }
    }
}

} // namespace lyric::core
