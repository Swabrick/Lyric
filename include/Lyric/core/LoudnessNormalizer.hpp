#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lyric::core {

/// How the engine evens out the volume of different songs ("Track Loudness Balance"). This is NOT compression
/// and NOT the master volume: it only changes the gain of a whole song (or album), by a bounded amount.
enum class LoudnessMode { Off, Balanced, Strong, Night, Custom };

const char* loudnessModeName(LoudnessMode mode);                 // "off" | "balanced" | "strong" | "night" | "custom"
LoudnessMode parseLoudnessMode(std::string_view name);           // unknown -> Balanced

struct LoudnessSettings {
    LoudnessMode mode = LoudnessMode::Balanced;
    /// Only used by Custom: the level songs are brought to, and how much gain may be added / taken away.
    double customTargetLufs = -16.0;
    double customMaxBoostDb = 6.0;
    double customMaxCutDb = 12.0;
    /// Songs are never boosted past this true-peak level (dBTP); the final limiter uses it as its ceiling too.
    double ceilingDbtp = -1.0;
    /// Keep the loudness differences between the songs of one album (falls back to per-song when unknown).
    bool albumMode = false;

    bool operator==(const LoudnessSettings&) const = default;
};

/// The numbers a mode stands for.
struct ResolvedLoudness {
    bool active = true;
    double targetLufs = -16.0;
    double maxBoostDb = 6.0;
    double maxCutDb = 12.0;
    /// How far past the ceiling a boost may aim and leave the last dB to the limiter (0 = never).
    double limiterAssistDb = 0.0;
    double ceilingDbtp = -1.0;
};

ResolvedLoudness resolveLoudness(const LoudnessSettings& settings);

/// What measuring a song yields. Versioned so old stored values are not trusted after the method changes.
constexpr int kLoudnessAnalysisVersion = 2;

struct TrackLoudnessInfo {
    std::optional<double> integratedLufs;
    std::optional<double> loudnessRangeLu;
    double samplePeak = 0.0;  ///< linear
    double truePeak = 0.0;    ///< linear, >= samplePeak
    double durationSeconds = 0.0;
    bool complete = false;
    int analysisVersion = kLoudnessAnalysisVersion;

    double samplePeakDbfs() const;
    double truePeakDbtp() const;
};

enum class GainLimit {
    None,           ///< the target was reached
    Off,            ///< normalisation is off
    NoMeasurement,  ///< not analysed (yet): no gain applied
    Unreliable,     ///< silence or too short to measure: no gain applied
    BoostLimit,     ///< wanted more boost than allowed
    CutLimit,       ///< wanted more cut than allowed
    PeakSafety,     ///< boost reduced so the true peak stays under the ceiling
};

const char* gainLimitName(GainLimit limit);

struct LoudnessGain {
    double wantedDb = 0.0;   ///< what it takes to reach the target
    double appliedDb = 0.0;  ///< what is actually applied after the limits
    GainLimit limit = GainLimit::None;
    double predictedTruePeakDbtp = -120.0;
};

/// The gain for one song. `albumGainDb`, when given, replaces the song's own wanted gain (album mode).
LoudnessGain computeLoudnessGain(const TrackLoudnessInfo& info, const ResolvedLoudness& rules,
                                 std::optional<double> albumGainDb = std::nullopt);

/// The loudness of several songs played as one: the duration-weighted energy mean of their integrated loudness.
std::optional<double> combineLoudness(const std::vector<std::pair<double, double>>& lufsAndSeconds);

}  // namespace lyric::core
