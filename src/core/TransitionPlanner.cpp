#include "Lyric/core/TransitionPlanner.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace lyric::core {

namespace {

// Tempo ratio of two tracks after allowing for half/double time: 70 BPM and
// 140 BPM share a beat grid, so they count as matched.
double foldedTempoRatio(double outgoingBpm, double incomingBpm) {
    double ratio = incomingBpm / outgoingBpm;
    while (ratio > 1.5) {
        ratio /= 2.0;
    }
    while (ratio < 0.75) {
        ratio *= 2.0;
    }
    return ratio;
}

bool hasUsableTempo(const TrackAnalysis& t, const TransitionOptions& o) {
    return t.bpm > 0.0 && t.bpmConfidence >= o.minTempoConfidence && t.beatPeriodSeconds > 0.0 &&
           t.openingBeatSeconds.has_value() && t.closingBeatSeconds.has_value();
}

} // namespace

double trackGainDb(const TrackAnalysis& track, const TransitionOptions& options) {
    if (!options.matchLoudness || !track.loudnessLufs.has_value()) {
        return 0.0;
    }
    double gain = loudnessGainDb(*track.loudnessLufs, options.targetLoudnessLufs);
    gain = std::clamp(gain, -options.maxCutDb, options.maxBoostDb);

    // Don't boost into clipping.
    if (track.peak > 0.0 && gain > 0.0) {
        const double headroomDb = 20.0 * std::log10(options.peakCeiling / track.peak);
        gain = std::min(gain, std::max(0.0, headroomDb));
    }
    return gain;
}

TransitionPlan planTransition(const TrackAnalysis& outgoing, const TrackAnalysis& incoming,
                              const TransitionOptions& options) {
    if (options.intelligence != TransitionIntelligence::Off) {
        return planIntelligentTransition(outgoing, incoming, options);
    }
    TransitionPlan plan;
    std::ostringstream why;

    plan.outgoingGainDb = trackGainDb(outgoing, options);
    plan.incomingGainDb = trackGainDb(incoming, options);

    // --- How long should the fade be? ---
    double wanted = options.preferredCrossfadeSeconds;

    if (options.harmonicAware && outgoing.closingKey && incoming.openingKey &&
        outgoing.closingKey->confidence >= options.minKeyConfidence &&
        incoming.openingKey->confidence >= options.minKeyConfidence) {
        const bool compatible = harmonicallyCompatible(outgoing.closingKey->key, incoming.openingKey->key);
        plan.keysCompatible = compatible;
        why << outgoing.closingKey->key.camelot() << " -> " << incoming.openingKey->key.camelot();
        if (compatible) {
            why << " (compatible keys). ";
        } else {
            wanted *= options.clashingKeyFadeFactor;
            why << " (clashing keys: shorter fade). ";
        }
    }

    // A fade can't be longer than half of either track.
    double ceiling = options.maxCrossfadeSeconds;
    if (outgoing.durationSeconds > 0.0) {
        ceiling = std::min(ceiling, outgoing.durationSeconds / 2.0);
    }
    if (incoming.durationSeconds > 0.0) {
        ceiling = std::min(ceiling, incoming.durationSeconds / 2.0);
    }
    const double floorSeconds = std::min(options.minCrossfadeSeconds, ceiling);

    // --- Can the beats be lined up? ---
    bool beatSynced = false;
    if (options.beatSync && hasUsableTempo(outgoing, options) && hasUsableTempo(incoming, options)) {
        const double ratio = foldedTempoRatio(outgoing.bpm, incoming.bpm);
        if (std::abs(ratio - 1.0) <= options.maxTempoDifference) {
            beatSynced = true;
            plan.tempoMatched = true;
            // Play the incoming track at the outgoing tempo (a difference under 0.3 % is not worth a change).
            if (options.tempoSync && std::abs(ratio - 1.0) >= 0.003) {
                plan.incomingRate = 1.0 / ratio;
                why << "incoming tempo adjusted " << std::showpos << std::lround((plan.incomingRate - 1.0) * 1000.0) / 10.0 << std::noshowpos << " %. ";
            }
        } else {
            why << "tempos differ too much for beat sync (" << std::lround(outgoing.bpm) << " vs "
                << std::lround(incoming.bpm) << " BPM). ";
        }
    }

    if (beatSynced) {
        const double period = outgoing.beatPeriodSeconds;

        // Whole bars (4 beats) when the fade is long enough to hold one,
        // otherwise whole beats.
        double beats = wanted / period;
        if (beats >= 4.0) {
            beats = std::max(4.0, std::round(beats / 4.0) * 4.0);
        } else {
            beats = std::max(1.0, std::round(beats));
        }
        // Keep inside the allowed range, still on whole beats.
        while (beats * period > ceiling && beats > 1.0) {
            beats -= (beats > 4.0 ? 4.0 : 1.0);
        }
        while (beats * period < floorSeconds) {
            beats += 1.0;
        }
        plan.crossfadeSeconds = beats * period;

        // Latest outgoing beat that still lets the whole fade finish by the
        // end of the track.
        const double latestStart = outgoing.durationSeconds - plan.crossfadeSeconds;
        const double steps = std::floor((latestStart - *outgoing.closingBeatSeconds) / period + 1e-9);
        plan.crossfadeStartSeconds = *outgoing.closingBeatSeconds + steps * period;
        plan.crossfadeStartSeconds = std::max(0.0, plan.crossfadeStartSeconds);

        // Enter the new track on ITS first beat so the grids coincide.
        plan.incomingStartSeconds = *incoming.openingBeatSeconds;

        plan.curve = CrossfadeCurve::BeatSynchronized;
        why << "beat-synced " << std::lround(beats) << " beats at " << std::lround(outgoing.bpm) << " BPM.";
    } else {
        plan.crossfadeSeconds = std::clamp(wanted, floorSeconds, ceiling);
        plan.crossfadeStartSeconds = std::max(0.0, outgoing.durationSeconds - plan.crossfadeSeconds);
        plan.incomingStartSeconds = 0.0;
        plan.curve = CrossfadeCurve::EqualPower;
        why << "equal-power fade.";
    }

    plan.summary = why.str();
    return plan;
}

} // namespace lyric::core
