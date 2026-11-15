#include "Lyric/core/LoudnessNormalizer.hpp"

#include <algorithm>
#include <cmath>

namespace lyric::core {

const char* loudnessModeName(LoudnessMode mode) {
    switch (mode) {
    case LoudnessMode::Off: return "off";
    case LoudnessMode::Balanced: return "balanced";
    case LoudnessMode::Strong: return "strong";
    case LoudnessMode::Night: return "night";
    case LoudnessMode::Custom: return "custom";
    }
    return "balanced";
}

LoudnessMode parseLoudnessMode(std::string_view name) {
    if (name == "off") return LoudnessMode::Off;
    if (name == "strong") return LoudnessMode::Strong;
    if (name == "night") return LoudnessMode::Night;
    if (name == "custom") return LoudnessMode::Custom;
    return LoudnessMode::Balanced;
}

ResolvedLoudness resolveLoudness(const LoudnessSettings& s) {
    ResolvedLoudness r;
    r.ceilingDbtp = std::clamp(s.ceilingDbtp, -6.0, -0.1);
    switch (s.mode) {
    case LoudnessMode::Off:
        r.active = false;
        r.targetLufs = -16.0;
        r.maxBoostDb = 0.0;
        r.maxCutDb = 0.0;
        break;
    case LoudnessMode::Balanced:
        // Moderate: a standard player level, a modest boost, and a larger cut than boost.
        r.targetLufs = -16.0;
        r.maxBoostDb = 6.0;
        r.maxCutDb = 12.0;
        break;
    case LoudnessMode::Strong:
        // Tighter: a louder target, more boost, and the limiter may take the last 1.5 dB of a boost.
        r.targetLufs = -14.0;
        r.maxBoostDb = 10.0;
        r.maxCutDb = 18.0;
        r.limiterAssistDb = 1.5;
        break;
    case LoudnessMode::Night:
        // Quiet and restrained: a low target, little boost, extra true-peak margin.
        r.targetLufs = -20.0;
        r.maxBoostDb = 4.0;
        r.maxCutDb = 18.0;
        r.ceilingDbtp = std::min(r.ceilingDbtp, -2.0);
        break;
    case LoudnessMode::Custom:
        r.targetLufs = std::clamp(s.customTargetLufs, -30.0, -8.0);
        r.maxBoostDb = std::clamp(s.customMaxBoostDb, 0.0, 12.0);
        r.maxCutDb = std::clamp(s.customMaxCutDb, 0.0, 24.0);
        break;
    }
    return r;
}

double TrackLoudnessInfo::samplePeakDbfs() const {
    return samplePeak > 0.0 ? 20.0 * std::log10(samplePeak) : -120.0;
}

double TrackLoudnessInfo::truePeakDbtp() const {
    const double p = std::max(truePeak, samplePeak);
    return p > 0.0 ? 20.0 * std::log10(p) : -120.0;
}

const char* gainLimitName(GainLimit limit) {
    switch (limit) {
    case GainLimit::None: return "target reached";
    case GainLimit::Off: return "off";
    case GainLimit::NoMeasurement: return "not measured yet";
    case GainLimit::Unreliable: return "too quiet or short to measure";
    case GainLimit::BoostLimit: return "boost limit";
    case GainLimit::CutLimit: return "cut limit";
    case GainLimit::PeakSafety: return "peak protection";
    }
    return "";
}

LoudnessGain computeLoudnessGain(const TrackLoudnessInfo& info, const ResolvedLoudness& rules,
                                 std::optional<double> albumGainDb) {
    LoudnessGain out;
    if (!rules.active) {
        out.limit = GainLimit::Off;
        return out;
    }
    if (!info.integratedLufs.has_value()) {
        // No gated loudness at all: silence, or shorter than one measurement block.
        out.limit = info.complete ? GainLimit::Unreliable : GainLimit::NoMeasurement;
        return out;
    }
    const double lufs = *info.integratedLufs;
    // A track this quiet is silence, near-silence or a damaged file: a huge gain from it would only raise noise.
    if (lufs < -55.0 || (info.complete && info.durationSeconds > 0.0 && info.durationSeconds < 1.0)) {
        out.limit = GainLimit::Unreliable;
        return out;
    }

    out.wantedDb = albumGainDb.value_or(rules.targetLufs - lufs);
    double applied = std::clamp(out.wantedDb, -rules.maxCutDb, rules.maxBoostDb);
    if (applied > out.wantedDb) {
        out.limit = GainLimit::CutLimit;
    } else if (applied < out.wantedDb) {
        out.limit = GainLimit::BoostLimit;
    }
    // (a cut can be limited from either side only when wanted is beyond the range; the comparison above is exact)

    if (applied > 0.0) {
        const double tp = info.truePeakDbtp();
        const double room = rules.ceilingDbtp - tp + rules.limiterAssistDb;
        if (applied > room) {
            applied = std::max(0.0, room);
            out.limit = GainLimit::PeakSafety;
        }
    }
    out.appliedDb = applied;
    out.predictedTruePeakDbtp = info.truePeakDbtp() + applied;
    if (out.limit == GainLimit::None && std::abs(out.wantedDb - out.appliedDb) > 0.05) {
        out.limit = GainLimit::BoostLimit;
    }
    return out;
}

std::optional<double> combineLoudness(const std::vector<std::pair<double, double>>& lufsAndSeconds) {
    double energy = 0.0;
    double seconds = 0.0;
    for (const auto& [lufs, dur] : lufsAndSeconds) {
        if (dur <= 0.0) continue;
        energy += std::pow(10.0, lufs / 10.0) * dur;
        seconds += dur;
    }
    if (seconds <= 0.0) {
        return std::nullopt;
    }
    return 10.0 * std::log10(energy / seconds);
}

}  // namespace lyric::core
