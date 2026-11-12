#pragma once

#include <cstddef>

namespace lyric::core {

/// Every tunable number of Lyric Pulse in one place (starting defaults, to be tuned by listening tests):
/// the shares of Song Radio and Discover, the scoring weights, the duplicate thresholds and the time windows.
struct PulseConfig {
    // ---- Song Radio: rolling targets (close matches / adjacent discoveries / exploratory picks) ----
    double radioCloseRatio = 0.50;
    double radioAdjacentRatio = 0.35;
    double radioExploreRatio = 0.15;
    int radioStageAdjacentAfter = 3;     ///< songs played before the radio starts to widen
    int radioStageExploreAfter = 8;      ///< songs played before it starts to explore
    int radioBatchSize = 12;
    int targetRadioBuffer = 12;          ///< queue length below which more is fetched

    // ---- Discover: familiar / adjacent / experimental across the whole feed ----
    double discoverFamiliarRatio = 0.40;
    double discoverAdjacentRatio = 0.40;
    double discoverExploreRatio = 0.20;

    // ---- Scoring weights (Song Radio); renormalised over the dimensions that have evidence ----
    double wMusicalSimilarity = 0.25;
    double wTaste = 0.25;
    double wMoodContinuity = 0.15;
    double wGenre = 0.10;
    double wArtist = 0.10;
    double wDiscovery = 0.10;
    double wFreshness = 0.05;

    // ---- Variety ----
    int maxConsecutiveSameArtist = 2;
    int maxPerArtistInBatch = 2;
    int maxPerAlbumInBatch = 3;
    double mmrLambdaClose = 0.85;        ///< relevance weight while staying close
    double mmrLambdaAdjacent = 0.65;
    double mmrLambdaExplore = 0.50;
    double minExploreScore = 0.45;       ///< an exploratory pick must be at least this good
    double minCandidateConfidence = 0.30;

    // ---- Duplicates ----
    double duplicateHigh = 0.80;
    double duplicateMedium = 0.55;
    double duplicateLow = 0.30;
    double durationTightSeconds = 2.5;
    double durationLooseSeconds = 6.0;
    double durationMismatchSeconds = 12.0;

    // ---- Windows ----
    int recentTrackAvoidHours = 24;
    int exposureWindowHours = 72;        ///< a card shown this recently counts as "already seen"
    double longTermHalfLifeDays = 45.0;
    double sessionHalfLifeMinutes = 90.0;

    // ---- Playlists ----
    int playlistDefaultLength = 30;
    double playlistDiscoveryRatio = 0.35;
    int playlistMaxPerArtist = 2;

    // ---- Tempo tolerance for similarity (BPM) ----
    double bpmTolerance = 25.0;
};

} // namespace lyric::core
