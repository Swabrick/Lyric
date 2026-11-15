#pragma once

#include "Lyric/core/Biquad.hpp"

#include <span>

namespace lyric::core {

/// Everything that can add level before the output, and how much room was made for it.
struct HeadroomReport {
    double eqBoostDb = 0.0;         ///< the highest point of the equalizer's response (0 when it only cuts)
    double bassBoostDb = 0.0;       ///< the same for the bass stage on its own
    double totalBoostDb = 0.0;      ///< the highest point of EQ and bass TOGETHER (they overlap and add)
    double preampDb = 0.0;          ///< the attenuation applied before the boosts (<= 0)
    double loudnessGainDb = 0.0;    ///< the song's loudness-balance gain
    double crossfadeAllowanceDb = 3.0;  ///< two songs can sum to this much more than either (limiter catches it)
    double predictedPeakDbfs = -120.0;  ///< where a full-scale song would peak after all of the above
};

/// Works out the preamp that keeps boosts from piling up past full scale. The limiter stays the safety net; this
/// is the "good gain staging" that keeps it from having to work. Pure functions: no state, no allocation.
class HeadroomManager {
public:
    static constexpr double kSafetyMarginDb = 0.5;  ///< for filter interaction and inter-sample peaks
    static constexpr double kNegligibleDb = 0.05;   ///< a boost this small needs no preamp (keeps Neutral untouched)

    /// The highest point of the combined response of `sections` between 20 Hz and 20 kHz (never below 0).
    static double peakResponseDb(std::span<const BiquadCoeffs> sections, double sampleRate);

    /// The preamp (<= 0 dB) for a given boost.
    static double preampForBoost(double boostDb);

    /// How much louder (+) or quieter (-) the combined response makes typical music, in dB: the K-weighted
    /// average of the response over a pink-ish spectrum. Used to loudness-match an A/B comparison.
    static double loudnessChangeDb(std::span<const BiquadCoeffs> sections, double preampDb, double sampleRate);
};

}  // namespace lyric::core
