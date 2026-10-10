#include "Lyric/core/Energy.hpp"

#include <algorithm>

namespace lyric::core {

namespace {

constexpr double kQuietLufs = -30.0;   // scores 0
constexpr double kLoudLufs = -8.0;     // scores 1
constexpr double kSlowBpm = 60.0;      // scores 0
constexpr double kFastBpm = 160.0;     // scores 1
constexpr double kNeutralTempo = 0.35; // used when no steady beat was found
constexpr double kActivityHalfPoint = 0.4;  // activity at which that component reads 0.5

constexpr double kLoudnessWeight = 0.40;
constexpr double kTempoWeight = 0.20;
constexpr double kActivityWeight = 0.40;

double clamp01(double value) {
    return std::clamp(value, 0.0, 1.0);
}

} // namespace

double computeEnergy(std::optional<double> loudnessLufs, double bpm, double bpmConfidence, double activity) {
    if (!loudnessLufs) {
        return 0.0;  // silent track
    }
    const double loudness = clamp01((*loudnessLufs - kQuietLufs) / (kLoudLufs - kQuietLufs));

    const double confidence = clamp01(bpmConfidence);
    const double tempoFromBpm = clamp01((bpm - kSlowBpm) / (kFastBpm - kSlowBpm));
    const double tempo = bpm > 0.0 ? confidence * tempoFromBpm + (1.0 - confidence) * kNeutralTempo : kNeutralTempo;

    const double clampedActivity = std::max(0.0, activity);
    const double activityScore = clampedActivity / (clampedActivity + kActivityHalfPoint);

    const double score = kLoudnessWeight * loudness + kTempoWeight * tempo + kActivityWeight * activityScore;
    return std::clamp(10.0 * score, 0.0, 10.0);
}

} // namespace lyric::core
