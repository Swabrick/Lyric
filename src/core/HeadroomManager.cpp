#include "Lyric/core/HeadroomManager.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lyric::core {

namespace {

constexpr int kGridPoints = 96;

double gridHz(int i, double sampleRate) {
    const double lo = 20.0;
    const double hi = std::min(20000.0, 0.45 * sampleRate);
    return lo * std::pow(hi / lo, static_cast<double>(i) / (kGridPoints - 1));
}

}  // namespace

double HeadroomManager::peakResponseDb(std::span<const BiquadCoeffs> sections, double sampleRate) {
    double peak = 0.0;
    for (int i = 0; i < kGridPoints; ++i) {
        const double hz = gridHz(i, sampleRate);
        double db = 0.0;
        for (const BiquadCoeffs& s : sections) {
            if (!s.isIdentity()) {
                db += s.magnitudeDb(sampleRate, hz);
            }
        }
        peak = std::max(peak, db);
    }
    return peak;
}

double HeadroomManager::preampForBoost(double boostDb) {
    if (boostDb <= kNegligibleDb) {
        return 0.0;
    }
    return -(boostDb + kSafetyMarginDb);
}

double HeadroomManager::loudnessChangeDb(std::span<const BiquadCoeffs> sections, double preampDb, double sampleRate) {
    // Equal weight per grid point = equal energy per octave (pink); the K-weighting is approximated by its
    // two stages' magnitudes: a 38 Hz high-pass and a +4 dB shelf above ~2 kHz.
    const BiquadCoeffs kHigh = BiquadCoeffs::highpass(sampleRate, 38.0, 0.5);
    double weighted = 0.0;
    double reference = 0.0;
    for (int i = 0; i < kGridPoints; ++i) {
        const double hz = gridHz(i, sampleRate);
        const double k = kHigh.magnitudeDb(sampleRate, hz) + (hz > 1700.0 ? 4.0 * std::min(1.0, (hz - 1700.0) / 2500.0) : 0.0);
        double db = preampDb;
        for (const BiquadCoeffs& s : sections) {
            if (!s.isIdentity()) {
                db += s.magnitudeDb(sampleRate, hz);
            }
        }
        weighted += std::pow(10.0, (db + k) / 10.0);
        reference += std::pow(10.0, k / 10.0);
    }
    return 10.0 * std::log10(weighted / reference);
}

}  // namespace lyric::core
