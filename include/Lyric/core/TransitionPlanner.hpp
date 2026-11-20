#pragma once

#include "Lyric/core/TrackAnalyzer.hpp"
#include "Lyric/core/TransitionEnvelope.hpp"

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

/// How much the planner may think about the music at a song change.
enum class TransitionIntelligence {
    Off,       ///< the older planner: fade length from beats and keys only
    Balanced,  ///< avoid lead-vocal collisions strongly, tolerate a little uncertainty
    Strict,    ///< no lead-vocal overlap at all; when unsure, hand off briefly and cleanly
};
enum class TransitionLength { Short, Balanced, Long, Adaptive };
enum class TransitionStylePreference { Automatic, VocalSafe, BeatLed, Atmospheric };

/// The kind of transition the planner chose (shown to the user in a few words).
enum class TransitionStyle {
    Legacy,              ///< planned by the older planner
    VocalSafe,           ///< the two lead vocals never overlap
    InstrumentalRunway,  ///< the next song comes in underneath as instrumental, its vocal waits for the handoff
    BeatLocked,          ///< beat grids aligned, tempo matched, groove carried across
    PercussionSafe,      ///< two driving rhythm parts are kept from fighting
    Atmospheric,         ///< a long, gentle blend of two spacious, vocal-free passages
    HarmonicGlide,       ///< compatible keys, a longer blend
    CleanHandoff,        ///< a short, clean cut-over (clashing material, or not enough information)
};

const char* transitionStyleName(TransitionStyle style);            // "Vocal-safe handoff", ...
const char* transitionIntelligenceName(TransitionIntelligence v);  // "off" | "balanced" | "strict"
TransitionIntelligence parseTransitionIntelligence(const char* name);
const char* transitionLengthName(TransitionLength v);              // "short" | "balanced" | "long" | "adaptive"
TransitionLength parseTransitionLength(const char* name);
const char* transitionStylePreferenceName(TransitionStylePreference v);  // "auto" | "vocal" | "beat" | "atmospheric"
TransitionStylePreference parseTransitionStylePreference(const char* name);

struct TransitionOptions {
    // ---- transition intelligence ----
    TransitionIntelligence intelligence = TransitionIntelligence::Off;  ///< the application sets Balanced
    TransitionLength length = TransitionLength::Balanced;
    TransitionStylePreference stylePreference = TransitionStylePreference::Automatic;
    /// Keep lead vocals from colliding (needs the vocal analysis; without it the planner stays short and careful).
    bool vocalProtection = true;
    /// Both songs must be at least this loud (as a gain, 0..1) for two things to count as heard together.
    double audibleGain = 0.30;
    /// Length of the short clean handoff, and the longest blend allowed when the vocals are not known.
    double microfadeSeconds = 0.40;
    double conservativeSeconds = 2.0;
    /// The fade used when no plan could be made (analysis missing or late) while intelligence is on: short and
    /// plain, never the long generic overlap.
    double fallbackSeconds = 1.0;
    /// The earliest moment a fade may start in the outgoing song / the earliest the incoming song may be entered
    /// (set by the engine: where playback is now, and where the next song's music begins).
    double earliestStartSeconds = 0.0;
    double incomingEarliestEntrySeconds = 0.0;
    /// Whether the mixer keeps the power steady for two similar songs (see Crossfader).
    bool correlationAware = true;
    /// Hand the low end over instead of summing two basslines when both songs drive a rhythm through a longer overlap.
    bool bassHandover = true;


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

    // ---- filled by the intelligent planner ----
    TransitionStyle style = TransitionStyle::Legacy;
    EnvelopeSpec envelope = EnvelopeSpec::equalPower();
    bool correlationAware = false;
    bool bassHandover = false;       ///< one bassline at a time through the overlap (two driving rhythm parts)
    bool beatLocked = false;
    bool phraseAligned = false;
    bool vocalSafe = false;          ///< the vocal analysis was reliable and no lead vocals overlap
    bool vocalsKnown = false;        ///< both songs had a usable vocal analysis
    double expectedVocalOverlapSeconds = 0.0;
    double confidence = 0.0;         ///< 0..1: how much the choice rests on measured evidence
    std::string label;               ///< a few words for the screen, e.g. "Vocal-safe handoff \u00B7 3.0 s"
};

/// The planner of `options.intelligence != Off`. Public so it can be tested on its own.
TransitionPlan planIntelligentTransition(const TrackAnalysis& outgoing, const TrackAnalysis& incoming,
                                         const TransitionOptions& options);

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
