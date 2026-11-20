#pragma once

#include "Lyric/core/ActivityAnalysis.hpp"

#include <vector>

namespace lyric::core {

/// Where the bars and the phrases of a song are, as far as the audio shows.
struct PhraseStructure {
    int downbeatPhase = -1;          ///< which beat (counting from the opening beat, 0..3) starts a bar; -1 unknown
    double downbeatConfidence = 0.0; ///< 0..1
    int barsPerPhrase = 0;           ///< 4 or 8 (0 unknown)
    double phraseConfidence = 0.0;   ///< 0..1: how clearly the music changes at the phrase boundaries
    std::vector<double> phraseStarts; ///< seconds: the start of each phrase on the bar grid (the first is at or after 0)
};

/// Finds the first beat of the bar and the phrase boundaries from a beat grid that is already known.
///
/// Downbeat: kicks and bass hits are stronger on the first beat of a bar, so the beat position (mod 4) with the
/// largest accumulated low-band onset is taken as the bar's start. Phrases: each bar is described by its level, low
/// onsets, vocal and percussion activity; the phrase length (4 or 8 bars) and offset that put the biggest change
/// between the bars before and after the boundary are chosen.
///
/// A heuristic for 4/4 music with a steady tempo; for anything else the confidences come out low and callers should not
/// rely on the answer.
PhraseStructure analyzePhrases(const HopFeatures& features, const ActivityProfile* profile, double openingBeatSeconds,
                               double beatPeriodSeconds, double durationSeconds);

}  // namespace lyric::core
