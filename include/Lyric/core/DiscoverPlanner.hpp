#pragma once

#include "Lyric/core/ListeningLog.hpp"

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace lyric::core {

/// What the listener's history says, in the shape the planner needs.
struct TasteSummary {
    std::vector<Scored> artists;               ///< best first
    std::vector<Scored> genres;                ///< best first
    std::vector<std::string> recentArtists;    ///< distinct, newest first
    std::vector<std::string> recentTitles;     ///< "Title Artist", newest first
    bool hasHistory() const { return !artists.empty(); }
};

/// One shelf of the Discover screen: what to call it and which searches fill it.
struct SectionPlan {
    std::string id;         ///< stable name: "mixes", "recents", "recommended", "more-like", "recent-based", "genre-1", ...
    std::string title;
    std::string subtitle;
    std::string kind;       ///< "songs", "artists", "albums", "mixes" or "recents"
    std::vector<std::string> queries;   ///< run in order until the shelf has enough
    std::size_t maxItems = 12;
    std::string tag;        ///< the artist or genre the shelf is about ("" if none)
};

struct PlannerInput {
    TasteSummary taste;
    std::uint64_t seed = 1;          ///< a new seed for every Refresh
    int year = 2026;
    int month = 1;                   ///< 1..12
    std::set<std::string> avoid;     ///< queries and genres shown in the last refreshes: not repeated while there is a choice
};

/// Decides what Discover shows: personal shelves from the history ("Your top mixes", "Recents", "More like ...",
/// "Based on your recent listening", "Recommended for today", ...) and general ones (genres, popular artists and
/// songs, release radar, "Discover something new"). Pure and deterministic for a given input, and every new seed
/// picks different genres, artists and wording, so Refresh really brings new things.
std::vector<SectionPlan> planDiscover(const PlannerInput& input);

/// The English name of month 1..12 ("" outside).
const char* monthName(int month);

} // namespace lyric::core
