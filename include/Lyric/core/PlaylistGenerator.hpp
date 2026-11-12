#pragma once

#include "Lyric/core/RecommendationRanker.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lyric::core {

/// What the listener asked a playlist to be. The structured fields come from the person's own words (parseIntent) or
/// from a form; the search for candidates is up to the caller.
struct PlaylistIntent {
    std::string text;
    std::vector<std::string> genres;       ///< canonical genres asked for
    std::vector<std::string> moods;        ///< "Chill", "Upbeat" ... (moodName())
    std::string activity;                  ///< "workout", "study", "focus", "party", "late-night", "road-trip", "sleep", ""
    std::string seedArtist;                ///< folded; "" none
    std::string seedCanonicalId;
    std::optional<double> energyMin, energyMax;
    std::optional<double> bpmMin, bpmMax;
    int minYear = 0, maxYear = 0;
    int length = 30;
    double discoveryRatio = 0.35;          ///< 0 = only what they know ... 1 = only new
    bool allowExplicit = true;
    /// "auto" (from the activity), "energy-ramp", "steady", "late-night", "exploration" (familiar anchors between new songs)
    std::string sequencing = "auto";
};

/// Reads "chill late-night hip hop, mostly new artists, 25 songs" into an intent. Understands genre names, mood and
/// activity words, "new / fresh / discover" (more discovery), "familiar / favourites" (less), "N songs", an artist
/// after "like". Words it does not understand are left for the caller's text search.
PlaylistIntent parseIntent(std::string_view text);

struct PlaylistTrack {
    std::size_t candidate = 0;
    double score = 0.0;
    bool discovery = false;                ///< an artist the listener had not heard
    std::vector<std::string> reasons;
};

struct PlaylistResult {
    std::vector<PlaylistTrack> tracks;     ///< in play order
    bool complete = true;                  ///< false when fewer than asked for were good enough (never padded)
    std::vector<std::string> notes;        ///< "only 14 songs matched", "limited to 2 per artist"
};

/// Builds the playlist: hard filters and intent fit (genre, mood/energy/tempo ranges, years) combined with taste and
/// freshness; a discovery share of artists the listener has not heard, held to the intent so it cannot be junk; at
/// most `config.playlistMaxPerArtist` per artist; then ordered by the sequencing profile (an energy ramp for a
/// workout, a soft glide for late night, familiar anchors between new songs for exploration), without two songs by one
/// artist in a row. A playlist is never padded to its length with songs that do not fit.
PlaylistResult generatePlaylist(const PlaylistIntent& intent, const std::vector<RecommendationCandidate>& candidates,
                                const RecommendationContext& context);

} // namespace lyric::core
