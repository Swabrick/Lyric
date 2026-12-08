#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct sqlite3;

namespace lyric::core {

/// One song in the library. Paths are UTF-8 (see PathUtil.hpp).
struct LibraryTrack {
    std::int64_t id = 0;
    std::string path;
    std::string title;
    std::string artist;
    std::string album;
    std::string albumArtist;
    std::string genre;
    int year = 0;
    int trackNumber = 0;
    double durationSeconds = 0.0;
    std::int64_t modifiedAt = 0;   // file's last-modified time, to spot changed files on a rescan
    std::int64_t sizeBytes = 0;
    std::int64_t addedAt = 0;      // milliseconds since the epoch; kept when a file is re-scanned
    std::int64_t lastPlayedAt = 0; // 0 = never
    int playCount = 0;
    bool liked = false;
    /// Identity of the file's CONTENT (see fileFingerprint): survives moving and renaming. "" until it was computed.
    std::string fingerprint;
    /// False when the last complete scan did not find the file. The row is kept (likes, playlists, plays stay).
    bool available = true;
};

/// A song, album or artist the user told Lyric to leave out of suggestions (it stays in the library and in lists).
struct TasteExclusion {
    std::string kind;     ///< "song" (subject = track id), "album" (subject = "artist\x1falbum"), "artist" (subject = name)
    std::string subject;
    std::string mode;     ///< "exclude", "snooze" or "not_interested"
    std::int64_t until = 0;      ///< a snooze ends at this time (seconds since 1970); 0 = no end
    std::int64_t createdAt = 0;
};

struct LibraryAlbum {
    std::string album;
    std::string artist;   // the album artist, or the track artist when untagged
    int year = 0;
    int trackCount = 0;
    std::string coverPath;  // a track of the album, to take the artwork from
};

struct LibraryArtist {
    std::string name;
    int trackCount = 0;
    int albumCount = 0;
    std::string coverPath;
};

struct LibraryPlaylist {
    std::int64_t id = 0;
    std::string name;
    int trackCount = 0;
    std::string coverPath;  // first track, or empty
};

struct FileStamp {
    std::int64_t modifiedAt = 0;
    std::int64_t sizeBytes = 0;
};

struct LibrarySearchResults {
    std::vector<LibraryTrack> tracks;
    std::vector<LibraryArtist> artists;
    std::vector<LibraryAlbum> albums;
};

/// The music library: tracks, play statistics, likes, playlists and search
/// history, stored in one SQLite file. Safe to call from several threads (the
/// scanner writes while the UI reads); every method takes an internal lock.
class LibraryDatabase {
public:
    /// `utf8Path` is a file path, or ":memory:" for a throw-away database.
    explicit LibraryDatabase(const std::string& utf8Path);
    ~LibraryDatabase();
    LibraryDatabase(const LibraryDatabase&) = delete;
    LibraryDatabase& operator=(const LibraryDatabase&) = delete;

    bool isOpen() const { return db_ != nullptr; }

    // ---- Watched folders ----
    bool addFolder(const std::string& folder);
    /// Forgets the folder AND removes its tracks from the library.
    bool removeFolder(const std::string& folder);
    std::vector<std::string> folders() const;

    // ---- Tracks ----
    /// Wraps many upserts in one transaction (scanning thousands of files is
    /// far faster that way). Calls may nest; the outermost commit commits.
    void beginBatch();
    void commitBatch();

    /// Inserts a track, or updates the one with the same path. A re-scan keeps
    /// when the track was added, how often it was played, and whether it is liked.
    void upsertTrack(const LibraryTrack& track);
    std::optional<FileStamp> stampFor(const std::string& path) const;
    std::optional<LibraryTrack> track(const std::string& path) const;
    int trackCount() const;
    /// Removes tracks under `folder` that are not in `keep` (files that have
    /// been deleted). Returns how many were removed.
    int removeTracksNotIn(const std::string& folder, const std::set<std::string>& keep);

    // ---- Taste controls (schema version 2) ----
    bool setTasteExclusion(const std::string& kind, const std::string& subject, const std::string& mode,
                           std::int64_t until, std::int64_t now);
    bool removeTasteExclusion(const std::string& kind, const std::string& subject);
    /// The exclusions in force at `now` (a snooze that has ended is not in force; it is removed here).
    std::vector<TasteExclusion> tasteExclusions(std::int64_t now);
    /// Forgets what was learned from listening: play counts and last-played times go back to zero.
    bool clearListeningHistory();
    std::optional<LibraryTrack> trackById(std::int64_t id) const;

    // ---- Backup and restore ----
    /// Writes a consistent copy of the whole database to `path` (an SQLite file). False on failure.
    bool backupTo(const std::string& utf8Path) const;
    /// Replaces the content of this database with the SQLite file at `path`, which must be a Lyric library of any
    /// older or the current version (it is upgraded). Nothing changes if the file is not a usable library.
    bool restoreFrom(const std::string& utf8Path);

    // ---- Identity and availability (schema version 1) ----
    /// The rows whose content fingerprint is `fingerprint` (several when the same file was copied).
    std::vector<LibraryTrack> tracksWithFingerprint(const std::string& fingerprint) const;
    bool setFingerprint(std::int64_t id, const std::string& fingerprint);
    /// Re-points a row at a new path (the file was moved or renamed): its id, likes, play counts and playlist
    /// places stay. False if `newPath` already belongs to another row.
    bool movePath(std::int64_t id, const std::string& newPath);
    /// After a COMPLETE scan: rows whose path is in `presentPaths` become available, the others unavailable.
    /// Nothing is deleted. Returns how many rows are unavailable afterwards.
    int markAvailability(const std::set<std::string>& presentPaths);
    int unavailableCount() const;
    /// The schema version this database is at (the SQLite user_version).
    int schemaVersion() const;

    // ---- Lists ----
    std::vector<LibraryTrack> allTracks(int limit = 100000, int offset = 0) const;  // artist, album, track no.
    std::vector<LibraryTrack> recentlyAdded(int limit) const;
    std::vector<LibraryTrack> recentlyPlayed(int limit) const;
    std::vector<LibraryTrack> mostPlayed(int limit) const;  // only tracks played at least once
    std::vector<LibraryTrack> randomTracks(int limit) const;
    std::vector<LibraryTrack> likedTracks() const;          // newest like first is not tracked: by title
    std::vector<LibraryTrack> tracksOfAlbum(const std::string& album, const std::string& artist) const;
    std::vector<LibraryTrack> tracksOfArtist(const std::string& artist) const;
    std::vector<LibraryAlbum> albums(int limit = 100000) const;
    std::vector<LibraryArtist> artists(int limit = 100000) const;
    int likedCount() const;

    // ---- Search ----
    /// Every word of `query` must appear somewhere in a track's title, artist
    /// or album (accents and case ignored). Artists and albums match on their own names.
    LibrarySearchResults search(const std::string& query, int trackLimit = 50, int otherLimit = 12) const;

    // ---- Plays and likes ----
    void recordPlay(const std::string& path);
    void setLiked(const std::string& path, bool liked);

    // ---- Playlists ----
    std::int64_t createPlaylist(const std::string& name);  // 0 on failure
    bool renamePlaylist(std::int64_t id, const std::string& name);
    bool deletePlaylist(std::int64_t id);
    std::vector<LibraryPlaylist> playlists() const;
    /// Adds a track to the end of a playlist; false if it is already in it.
    bool addToPlaylist(std::int64_t id, const std::string& path);
    bool removeFromPlaylist(std::int64_t id, const std::string& path);
    /// Puts a playlist's songs in the order of `orderedPaths`, which must name exactly its current songs.
    /// False (and nothing changes) otherwise.
    bool reorderPlaylist(std::int64_t id, const std::vector<std::string>& orderedPaths);
    std::vector<LibraryTrack> playlistTracks(std::int64_t id) const;

    // ---- Search history ----
    void recordSearch(const std::string& query);
    std::vector<std::string> recentSearches(int limit) const;
    void clearSearches();

private:
    bool exec(const char* sql);
    bool migrate(const std::string& utf8Path);
    bool migrateToV2();
    bool columnExists(const char* table, const char* column) const;

    sqlite3* db_ = nullptr;
    mutable std::recursive_mutex mutex_;
    int batchDepth_ = 0;
};

} // namespace lyric::core
