#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct sqlite3; // forward declare - keeps sqlite3.h out of consumers, same pimpl-style spirit as AudioDecoder

namespace lyric::core {

/// A single catalogued track, as stored in the database.
struct TrackRecord {
    std::int64_t id = 0; // database row id
    std::string path;
    std::string contentHash;
    std::uint64_t fileId = 0;
    std::uint64_t fileSize = 0;
};

/// Thin wrapper around a SQLite database holding Module 2's track catalog
/// and the persistent shuffle deck state (the unplayed array U and played
/// array P from the handout). Every deck-mutating call writes straight
/// through to disk immediately - there's no in-memory-only state here -
/// so a crash or power loss never loses shuffle progress, which is the
/// whole point of a "100-Year Memory Deck".
class ShuffleDatabase {
public:
    ShuffleDatabase();
    ~ShuffleDatabase();

    ShuffleDatabase(const ShuffleDatabase&) = delete;
    ShuffleDatabase& operator=(const ShuffleDatabase&) = delete;

    /// Opens (creating if needed) the database at `path` and ensures the
    /// schema exists. Pass ":memory:" for a transient in-memory database
    /// (used by tests). Returns false on failure.
    bool open(const std::string& path);

    void close();

    // ---- Track catalog ----

    /// Inserts a new track, or updates the existing one if a track with
    /// this exact (contentHash, fileSize) already exists - so re-scanning
    /// a library doesn't create duplicate rows for unchanged files, even
    /// if the file's path has since changed (renamed/moved). Returns the
    /// track's row id, or -1 on failure.
    std::int64_t upsertTrack(const std::string& path, const std::string& contentHash,
                              std::uint64_t fileId, std::uint64_t fileSize);

    /// Looks up a track by its (contentHash, fileSize) pair.
    std::optional<TrackRecord> findTrackByHash(const std::string& contentHash, std::uint64_t fileSize);

    /// Returns every track currently in the catalog.
    std::vector<TrackRecord> allTracks();

    // ---- Deck state (the unplayed/played arrays) ----

    /// Replaces the ENTIRE stored unplayed deck with `trackIds`, in order
    /// (index 0 plays next).
    bool saveUnplayedDeck(const std::vector<std::int64_t>& trackIds);

    /// Replaces the ENTIRE stored played deck with `trackIds`, in order.
    bool savePlayedDeck(const std::vector<std::int64_t>& trackIds);

    std::vector<std::int64_t> loadUnplayedDeck();
    std::vector<std::int64_t> loadPlayedDeck();

private:
    bool ensureSchema();

    sqlite3* db_ = nullptr;
};

} // namespace lyric::core
