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
    std::vector<LibraryTrack> playlistTracks(std::int64_t id) const;

    // ---- Search history ----
    void recordSearch(const std::string& query);
    std::vector<std::string> recentSearches(int limit) const;
    void clearSearches();

private:
    bool exec(const char* sql);

    sqlite3* db_ = nullptr;
    mutable std::recursive_mutex mutex_;
    int batchDepth_ = 0;
};

} // namespace lyric::core
