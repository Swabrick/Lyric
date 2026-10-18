#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <vector>

struct sqlite3;

namespace lyric::core {

/// The persistent shuffle deck of Module 2, one deck per PLAY CONTEXT (the
/// whole library, one playlist, one album, ...), stored in SQLite so it
/// survives restarts and crashes.
///
/// Every member of a context is in exactly one of three states:
///   unplayed - still in the deck (ordered by a Fisher-Yates shuffle)
///   pending  - drawn for the play queue but not yet heard
///   played   - heard in the current cycle
///
/// INVARIANT: a track is not drawn again until every other track of the
/// context has been heard. "Pending" exists because the player draws a few
/// tracks AHEAD of the speakers: if the program dies (or the user changes
/// their mind) those tracks go back to the FRONT of the deck instead of being
/// wrongly counted as heard (rollbackPending()).
///
/// Members are identified by their path (UTF-8); the library layer already
/// keys tracks that way. (ShuffleEngine, the handout's folder-based engine,
/// identifies files by SHA-256 + file id; see ADR 0005 for why this layer
/// is keyed by library path.)
class ContextDeck {
public:
    /// `dbPath` may be ":memory:". `seed` 0 = seed from the OS.
    explicit ContextDeck(const std::string& dbPath, std::uint64_t seed = 0);
    ~ContextDeck();
    ContextDeck(const ContextDeck&) = delete;
    ContextDeck& operator=(const ContextDeck&) = delete;

    bool isOpen() const { return db_ != nullptr; }

    /// Makes the deck of `context` match `members`:
    ///  * a brand-new context is shuffled with Fisher-Yates;
    ///  * members that are new are inserted into RANDOM slots of the unplayed
    ///    deck (the played history is never touched);
    ///  * members that are gone are dropped from every state.
    /// Returns how many members were added.
    std::size_t sync(const std::string& context, const std::vector<std::string>& members);

    /// Takes the next track out of the unplayed deck (it becomes pending).
    /// When the deck is empty and `reshuffleWhenEmpty` is true, the played
    /// tracks are reshuffled into a new deck first (a new cycle; the track
    /// heard last is never the first of the new cycle unless it is the only
    /// track). Returns nullopt if the deck is empty and no reshuffle was
    /// allowed, or the context has no members.
    std::optional<std::string> draw(const std::string& context, bool reshuffleWhenEmpty);

    /// Marks `path` as heard (from unplayed or pending). Unknown paths are ignored.
    void confirm(const std::string& context, const std::string& path);

    /// Pending tracks go back to the front of the unplayed deck, in the
    /// order they were drawn.
    void rollbackPending(const std::string& context);

    /// The user-facing "reset play history": every member becomes unplayed
    /// and the whole deck is reshuffled.
    void resetHistory(const std::string& context);

    std::size_t unplayedCount(const std::string& context) const;
    std::size_t pendingCount(const std::string& context) const;
    std::size_t playedCount(const std::string& context) const;

    /// Unplayed paths in draw order (for tests and diagnostics).
    std::vector<std::string> unplayed(const std::string& context) const;

private:
    bool exec(const char* sql) const;
    std::size_t count(const std::string& context, int state) const;
    std::vector<std::string> paths(const std::string& context, int state) const;
    void rewriteAsUnplayed(const std::string& context, std::vector<std::string> members);

    sqlite3* db_ = nullptr;
    mutable std::mt19937_64 rng_;
};

} // namespace lyric::core
