#pragma once

#include "Lyric/core/ShuffleDatabase.hpp"

#include <optional>
#include <random>
#include <string>

namespace lyric::core {

/// The persistent, non-repeating shuffle engine from the handout's Module
/// 2 ("100-Year Memory Deck"): a Fisher-Yates-shuffled deck of unplayed
/// tracks (U) and a deck of already-played tracks (P), both persisted to
/// SQLite via ShuffleDatabase so progress survives restarts and crashes.
///
/// INVARIANT: a track is never repeated until every other track in the
/// library has played at least once in the current cycle. Once the
/// unplayed deck empties, the next call to next() automatically
/// reshuffles the played deck back into a fresh unplayed deck and a new
/// cycle begins.
class ShuffleEngine {
public:
    ShuffleEngine();

    /// Opens (or creates) the database at `dbPath`. Pass ":memory:" for a
    /// transient in-memory database (used by tests).
    bool open(const std::string& dbPath);

    /// Recursively scans `folderPath` for audio files (by extension),
    /// computing identity and upserting each into the catalog. Tracks not
    /// already known get inserted into RANDOM positions within the
    /// unplayed deck only - the played deck (history) is never touched by
    /// a scan, per the handout's "Dynamic Deck Mutability" requirement.
    /// Returns the number of newly discovered tracks.
    int scanFolder(const std::string& folderPath);

    /// Returns the path of the next track to play, advancing (and
    /// persisting) the deck state. Returns std::nullopt only if the
    /// catalog is genuinely empty.
    std::optional<std::string> next();

    /// The handout's explicit user-facing "Reset Play History / Repeat
    /// Track" command: clears play history and reshuffles the ENTIRE
    /// catalog into a fresh unplayed deck.
    void resetHistory();

    std::size_t unplayedCount();
    std::size_t playedCount();

private:
    ShuffleDatabase db_;
    std::mt19937_64 rng_;
};

} // namespace lyric::core
