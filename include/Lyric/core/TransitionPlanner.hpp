#pragma once

#include "Lyric/core/TrackAnalyzer.hpp"

#include <string>

namespace lyric::core {

enum class CrossfadeCurve {
    /// Constant-power blend (see Crossfader), timing chosen only by clock.
    EqualPower,

    /// Same constant-power blend, but the fade's start, length and the
    /// incoming track's entry point are all snapped to the beat grid so the
    /// two tracks' drums line up.
    BeatSynchronized,
};

struct TransitionOptions {
    /// Loudness every track is brought to, in LUFS. -16 suits music players
    /// (louder than the -23 broadcast standard).
    double targetLoudnessLufs = -16.0;
    bool matchLoudness = true;

    double preferredCrossfadeSeconds = 4.0;
    double minCrossfadeSeconds = 1.0;
    double maxCrossfadeSeconds = 12.0;

    bool beatSync = true;
    /// Also change the incoming song's speed a little (never more than maxTempoDifference) so its beats stay
    /// on the outgoing song's beats for the whole fade. Needs beatSync.
    bool tempoSync = true;
    /// Beat sync needs the two tempos within this fraction of each other
    /// (after allowing for half/double-time).
    double maxTempoDifference = 0.06;
    double minTempoConfidence = 0.3;

    /// Shorten the fade when the two keys clash.
    bool harmonicAware = true;
    double minKeyConfidence = 0.15;
    double clashingKeyFadeFactor = 0.5;

    /// Boosting a quiet track must not push its peaks past this (1.0 = clipping).
    double peakCeiling = 0.98;
    double maxBoostDb = 12.0;
    double maxCutDb = 24.0;
};

/// What to do at one track-to-track boundary. All times are in seconds.
struct TransitionPlan {
    CrossfadeCurve curve = CrossfadeCurve::EqualPower;

    /// Length of the fade.
    double crossfadeSeconds = 0.0;

    /// Where the fade begins, on the OUTGOING track's own timeline. The
    /// fade may end a little before the outgoing track does.
    double crossfadeStartSeconds = 0.0;

    /// Where in the INCOMING track playback starts (0, or its first beat so
    /// the beats line up with the outgoing track's).
    double incomingStartSeconds = 0.0;

    /// Gain to apply to each track so both play at the target loudness.
    double outgoingGainDb = 0.0;
    double incomingGainDb = 0.0;

    bool tempoMatched = false;

    /// Speed to play the incoming track at during the fade (1.0 = its own speed): 0.95 plays it 5 % slower
    /// so that its tempo equals the outgoing track's. The engine glides back to 1.0 after the fade.
    double incomingRate = 1.0;

    /// Set only when both keys were known confidently enough to compare.
    std::optional<bool> keysCompatible;

    /// Short human-readable explanation, for logs and the UI.
    std::string summary;
};

/// Gain in dB that brings a track to the target loudness, limited so its
/// peaks stay under the ceiling (0 for tracks with unknown loudness).
double trackGainDb(const TrackAnalysis& track, const TransitionOptions& options = {});

/// Chooses fade length, timing, curve and gains for the boundary between
/// two tracks (Module 1: "harmonic & tempo-aware transitions",
/// "loudness-matched", "adaptive crossfading curve"). Pure function of the
/// two analyses - no audio is touched.
TransitionPlan planTransition(const TrackAnalysis& outgoing, const TrackAnalysis& incoming,
                              const TransitionOptions& options = {});

} // namespace lyric::core
