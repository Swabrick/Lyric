#pragma once

#include "Lyric/core/PulseConfig.hpp"
#include "Lyric/core/SimilarityRanker.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lyric::core {

/// What is known about a song, local or online, in one shape. Anything unknown stays unknown (an empty optional /
/// list), never a made-up zero, and every group of facts says where it came from, because the facts are not equally
/// trustworthy: tags and measurements beat a provider's labels, which beat a guess from a shelf's name.
struct TrackFeatureSet {
    std::string canonicalTrackId;
    std::vector<std::string> genres;          ///< canonical genre names (see canonicalGenre)
    std::vector<std::string> subgenres;       ///< folded
    std::vector<std::string> artists;         ///< folded: the primary artist, then the featured ones
    std::vector<std::string> relatedArtists;  ///< folded: artists known to go with this one

    std::optional<double> bpm;
    std::optional<double> energy;             ///< 0..1
    std::optional<double> valence;
    std::optional<double> danceability;
    std::optional<double> acousticness;
    std::optional<double> instrumentalness;
    std::optional<double> speechiness;

    std::string mood;                         ///< "" unknown, else moodName(): "Chill", "Upbeat" ...
    std::vector<std::string> moodTags;
    std::optional<int> keyIndex;              ///< 0..11 (C = 0)
    std::optional<bool> minor;

    std::int64_t durationMs = 0;
    int releaseYear = 0;                      ///< 0 unknown
    double confidence = 0.0;                  ///< 0..1: how much of the above is actually known

    /// field group -> where it came from: "tags", "analysis", "provider", "inferred". Groups: "genre", "artist",
    /// "bpm", "energy", "mood", "key", "year".
    std::map<std::string, std::string> provenance;
};

/// How much a source is trusted (0..1).
double sourceTrust(const std::string& provenance);

/// From a local song's tags and Lyric's own analysis.
TrackFeatureSet featuresFromLocal(const TrackFeatures& local);

/// From what an online listing gives: the artist, the title, a length and perhaps a genre hint taken from the
/// shelf or the search that found it (low trust: "inferred").
TrackFeatureSet featuresFromOnline(const std::string& title, const std::string& artist, const std::string& genreHint,
                                   std::int64_t durationMs, int year = 0);

/// Fills the gaps of `base` from `extra` (never overwrites a better-trusted fact) and recomputes the confidence.
TrackFeatureSet mergeFeatures(TrackFeatureSet base, const TrackFeatureSet& extra);

/// 0..1 share of the facts above that are known.
double featureConfidence(const TrackFeatureSet& features);

struct SimilarityEvidence {
    double score = 0.5;                  ///< 0..1, confidence-weighted
    double confidence = 0.0;             ///< 0..1: how much evidence there was to compare
    std::vector<std::string> reasons;    ///< "similar_genre", "similar_tempo", "similar_energy", "similar_mood", "same_artist", "related_artist"
};

/// Confidence-aware similarity: S = sum(w*c*s) / sum(w*c) over the facts both songs have, so a missing fact is skipped,
/// not scored as zero. Tempo also matches at half and double speed (70 and 140 BPM).
SimilarityEvidence compareFeatures(const TrackFeatureSet& a, const TrackFeatureSet& b, const PulseConfig& config = {});

} // namespace lyric::core
