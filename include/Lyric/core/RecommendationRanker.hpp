#pragma once

#include "Lyric/core/DuplicateResolver.hpp"
#include "Lyric/core/PulseConfig.hpp"
#include "Lyric/core/RecordingIdentity.hpp"
#include "Lyric/core/TasteProfile.hpp"
#include "Lyric/core/TrackFeatureSet.hpp"

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace lyric::core {

/// One song that might be recommended, from whatever source found it.
struct RecommendationCandidate {
    RecordingIdentity identity;
    SourceRef source;
    TrackFeatureSet features;
    std::string origin;                 ///< "radio", "related", "search", "shelf", "library"
    double originRank = 0.0;            ///< 0..1: how high the source placed it (1 = first)
    bool playable = true;
    bool explicitContent = false;
    std::int64_t lastExposedAt = 0;     ///< seconds; 0 = never shown
    int exposureCount = 0;

    const std::string& artistKey() const { return identity.normalizedArtist; }
    const std::string& albumKey() const { return identity.normalizedAlbum; }
};

/// What the ranker knows about the moment it is asked in.
struct RecommendationContext {
    TrackFeatureSet seed;                          ///< the song the radio is about (or an empty set for a general playlist)
    RecordingIdentity seedIdentity;
    std::vector<TrackFeatureSet> recentSession;    ///< what played lately, oldest first (the last one steers continuity)
    std::vector<RecordingIdentity> recentIdentities;
    TasteProfile longTerm;
    TasteProfile session;
    std::set<std::string> excludedIds;             ///< canonical ids not to offer: queued, played in this session, shown today
    bool allowExplicit = true;
    std::int64_t now = 0;
    int currentYear = 2026;
    PulseConfig config;
};

struct ComponentScore {
    double value = 0.5;        ///< 0..1
    double confidence = 0.0;   ///< 0..1: how much evidence stands behind it
};

struct ScoreBreakdown {
    ComponentScore musical;
    ComponentScore taste;
    ComponentScore mood;
    ComponentScore genre;
    ComponentScore artist;
    ComponentScore discovery;
    ComponentScore freshness;
    double closeness = 0.0;    ///< how near the seed it is (0..1), for sorting candidates into close / adjacent / exploratory
};

struct RecommendationScore {
    double score = 0.0;                 ///< 0..1, confidence-weighted
    double confidence = 0.0;            ///< 0..1
    ScoreBreakdown parts;
    std::vector<std::string> reasons;   ///< "same_artist", "similar_mood", "matches_your_taste", "new_artist_fits_taste" ...
    bool accepted = true;               ///< false when a hard filter removed it
    std::string rejectedBecause;        ///< "unplayable", "already-queued", "explicit", "disliked-artist", "same-song-as-recent", "unidentified"
};

/// The hard filters: things that must never be recommended, whatever they score.
bool passesHardFilters(const RecommendationCandidate& candidate, const RecommendationContext& context, std::string* reason = nullptr);

/// Scores one candidate against the context: S = sum(w*c*s) / sum(w*c) over the seven dimensions (musical similarity,
/// taste, mood continuity, genre, artist relationship, discovery value, freshness), so a dimension without evidence
/// drops out instead of dragging the score to zero.
RecommendationScore scoreCandidate(const RecommendationCandidate& candidate, const RecommendationContext& context);

/// How alike two candidates are (0..1), for keeping a batch varied.
double candidateSimilarity(const RecommendationCandidate& a, const RecommendationCandidate& b, const PulseConfig& config);

struct DiversityOptions {
    std::size_t count = 10;
    double lambda = 0.7;                       ///< 1 = relevance only; lower = more variety
    int maxConsecutiveSameArtist = 2;
    int maxPerArtist = 2;
    int maxPerAlbum = 3;
    std::vector<std::string> precedingArtists; ///< the artists just before this batch (for the "in a row" rule)
    std::vector<std::size_t> alreadySelected;  ///< indices chosen earlier for the same batch (counted by the limits)
};

/// Maximal marginal relevance: repeatedly takes the candidate with the best  lambda*relevance - (1-lambda)*similarity to
/// what is already chosen, subject to the per-artist, per-album and "in a row" limits and never two recordings of one
/// song by one artist. `pool` lists the candidate indices to choose from; the result lists the chosen ones in order.
std::vector<std::size_t> selectDiverse(const std::vector<RecommendationCandidate>& candidates, const std::vector<double>& relevance,
                                       const std::vector<std::size_t>& pool, const DiversityOptions& options, const PulseConfig& config);

} // namespace lyric::core
