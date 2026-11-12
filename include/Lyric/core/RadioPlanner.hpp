#pragma once

#include "Lyric/core/RecommendationRanker.hpp"

#include <map>
#include <string>
#include <vector>

namespace lyric::core {

/// How far a Song Radio has travelled from its seed. It starts close (the listener asked for songs like THIS one),
/// widens to adjacent discoveries, and only then explores, so it neither drifts off at once nor repeats the
/// same sound for hours.
enum class RadioStage { CloseMatches, AdjacentDiscovery, Exploration };

/// What a track in the batch is for.
enum class Segment { Close, Adjacent, Explore };

const char* segmentName(Segment segment);

struct RadioMix {
    double close = 0.5;
    double adjacent = 0.35;
    double explore = 0.15;
};

/// The state of one radio: nothing here is persisted, a radio is a sitting.
struct RadioSession {
    std::string id;
    std::string seedCanonicalId;
    int playedCount = 0;                           ///< songs that have started
    std::vector<std::string> recentArtists;        ///< play order, newest last
    std::vector<std::string> queuedIds;            ///< canonical ids put in the queue (never offered again)
    std::map<std::string, Segment> segmentOf;      ///< which kind of pick each queued song was
    double exploreBias = 1.0;                      ///< 0.2..2: scales the exploration share by how well it has gone
    int exploreGood = 0;
    int exploreBad = 0;

    RadioStage stage(const PulseConfig& config) const;
};

/// The Close / Adjacent / Explore shares for the radio right now: by stage, then scaled by how the recent exploratory
/// picks were received (liked ones widen it, skipped ones pull it back toward the seed).
RadioMix radioMix(const RadioSession& session, const PulseConfig& config);

struct RadioPick {
    std::size_t candidate = 0;      ///< index into the candidate list
    Segment segment = Segment::Close;
    RecommendationScore score;
};

/// Chooses the next `count` songs (in play order) from `candidates`:
///   1. hard-filter and score every candidate;
///   2. sort the survivors into close / adjacent / exploratory by how near the seed they are and how much they add;
///   3. fill each share with the best of its kind, kept varied by maximal marginal relevance and the artist limits;
///   4. if a share runs short, fill from the neighbouring one (quality over quota: never an exploratory pick below
///      the quality bar, never a short list padded with junk);
///   5. order them so neighbours sound alike, with an exploratory pick never first and never twice in a row.
std::vector<RadioPick> planRadioBatch(const RadioSession& session, const std::vector<RecommendationCandidate>& candidates,
                                      const RecommendationContext& context, std::size_t count);

/// Remembers a batch as queued: its ids are never offered again and its segments are known for feedback.
void commitRadioBatch(RadioSession& session, const std::vector<RecommendationCandidate>& candidates, const std::vector<RadioPick>& batch);

/// A song of the radio started (counts toward the stage).
void noteRadioPlayed(RadioSession& session, const RecommendationCandidate& played);

/// How a queued song went (type: completed / skipped / liked / disliked ...). Exploratory picks steer the share of exploring.
void recordRadioFeedback(RadioSession& session, const std::string& canonicalId, ListeningEventType type, double listenedFraction);

} // namespace lyric::core
