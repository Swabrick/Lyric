// Tests of the library's schema upgrade and of the scan rules: moved files keep their identity, missing files are
// marked and never deleted, and a damaged listing cannot hurt the library.

#include "library_sync.hpp"
#include "library_rpc.hpp"
#include "json_min.hpp"

#include <gtest/gtest.h>
#include <sqlite3.h>

#include <atomic>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

using lyric::core::LibraryDatabase;
using lyric::core::LibraryTrack;
using lyric::core::TrackMetadata;
using lyric_mobile::ScanEntry;
using lyric_mobile::ScanSummary;
using lyric_mobile::SyncHooks;
using lyric_mobile::syncLibrary;

namespace {

// A pretend phone: files by path, each with content (its fingerprint) and tags.
struct Phone {
    struct File {
        std::string content;  // two files with the same content are the same recording
        std::string title;
        std::int64_t mtime = 1;
        bool readable = true;
    };
    std::map<std::string, File> files;
    int metadataReads = 0;
    int fingerprintReads = 0;

    void put(const std::string& path, const std::string& content, const std::string& title) {
        files[path] = File{content, title, 1, true};
    }
    void move(const std::string& from, const std::string& to) {
        files[to] = files[from];
        files.erase(from);
    }
    std::vector<ScanEntry> listing() const {
        std::vector<ScanEntry> out;
        for (const auto& [path, f] : files) {
            out.push_back(ScanEntry{path, static_cast<std::int64_t>(f.content.size()), f.mtime});
        }
        return out;
    }
    SyncHooks hooks() {
        SyncHooks h;
        h.readMetadata = [this](const std::string& path) -> std::optional<TrackMetadata> {
            ++metadataReads;
            const auto it = files.find(path);
            if (it == files.end() || !it->second.readable) return std::nullopt;
            TrackMetadata m;
            m.title = it->second.title;
            m.artist = "Artist";
            m.album = "Album";
            m.durationSeconds = 200;
            return m;
        };
        h.fingerprint = [this](const std::string& path) -> std::string {
            ++fingerprintReads;
            const auto it = files.find(path);
            return it == files.end() ? std::string() : "fp:" + it->second.content;
        };
        return h;
    }
};

ScanSummary scan(LibraryDatabase& db, Phone& phone, const std::vector<ScanEntry>* custom = nullptr) {
    std::atomic<int> processed{0};
    const std::atomic<bool> cancel{false};
    return syncLibrary(db, custom ? *custom : phone.listing(), phone.hooks(), processed, cancel);
}

std::string tempPath(const char* name) {
    const auto p = std::filesystem::temp_directory_path() / name;
    std::error_code ec;
    for (const char* ext : {"", "-wal", "-shm", ".before-v1"}) std::filesystem::remove(p.string() + ext, ec);
    return p.string();
}

}  // namespace

// ------------------------------------------------------------------ the first scan and the next ones

TEST(LibrarySyncTest, AFirstScanAddsEverythingAndNothingIsMissing) {
    LibraryDatabase db(":memory:");
    Phone phone;
    phone.put("/m/a.mp3", "aaa", "Alpha");
    phone.put("/m/b.mp3", "bbb", "Beta");
    const ScanSummary s = scan(db, phone);
    EXPECT_EQ(s.added, 2);
    EXPECT_EQ(s.unchanged, 0);
    EXPECT_EQ(s.missing, 0);
    EXPECT_EQ(db.trackCount(), 2);
    EXPECT_EQ(db.track("/m/a.mp3")->fingerprint, "fp:aaa");
    EXPECT_TRUE(db.track("/m/a.mp3")->available);
}

TEST(LibrarySyncTest, ASecondScanOfAnUnchangedPhoneReadsNoTags) {
    LibraryDatabase db(":memory:");
    Phone phone;
    phone.put("/m/a.mp3", "aaa", "Alpha");
    scan(db, phone);
    phone.metadataReads = 0;
    const ScanSummary s = scan(db, phone);
    EXPECT_EQ(s.unchanged, 1);
    EXPECT_EQ(s.added, 0);
    EXPECT_EQ(phone.metadataReads, 0);
}

TEST(LibrarySyncTest, AChangedFileIsReadAgainAndKeepsItsLikes) {
    LibraryDatabase db(":memory:");
    Phone phone;
    phone.put("/m/a.mp3", "aaa", "Alpha");
    scan(db, phone);
    db.setLiked("/m/a.mp3", true);
    phone.files["/m/a.mp3"].title = "Alpha (remaster)";
    phone.files["/m/a.mp3"].mtime = 2;
    const ScanSummary s = scan(db, phone);
    EXPECT_EQ(s.updated, 1);
    const auto t = db.track("/m/a.mp3");
    ASSERT_TRUE(t.has_value());
    EXPECT_EQ(t->title, "Alpha (remaster)");
    EXPECT_TRUE(t->liked);
}

// ------------------------------------------------------------------ moved files keep their identity

TEST(LibrarySyncTest, AMovedFileKeepsItsIdLikesPlaysAndPlaylistPlace) {
    LibraryDatabase db(":memory:");
    Phone phone;
    phone.put("/m/old/a.mp3", "aaa", "Alpha");
    phone.put("/m/b.mp3", "bbb", "Beta");
    scan(db, phone);
    const auto before = db.track("/m/old/a.mp3");
    ASSERT_TRUE(before.has_value());
    db.setLiked("/m/old/a.mp3", true);
    db.recordPlay("/m/old/a.mp3");
    const auto playlist = db.createPlaylist("Mine");
    db.addToPlaylist(playlist, "/m/b.mp3");
    db.addToPlaylist(playlist, "/m/old/a.mp3");

    phone.move("/m/old/a.mp3", "/m/new/Renamed.mp3");
    const ScanSummary s = scan(db, phone);

    EXPECT_EQ(s.moved, 1);
    EXPECT_EQ(s.added, 0);
    EXPECT_EQ(db.trackCount(), 2);  // no second copy of the song
    EXPECT_FALSE(db.track("/m/old/a.mp3").has_value());
    const auto after = db.track("/m/new/Renamed.mp3");
    ASSERT_TRUE(after.has_value());
    EXPECT_EQ(after->id, before->id);
    EXPECT_TRUE(after->liked);
    EXPECT_EQ(after->playCount, 1);
    EXPECT_TRUE(after->available);
    const auto tracks = db.playlistTracks(playlist);
    ASSERT_EQ(tracks.size(), 2u);
    EXPECT_EQ(tracks[1].path, "/m/new/Renamed.mp3");  // same place in the playlist
    EXPECT_EQ(s.missing, 0);
}

TEST(LibrarySyncTest, ACopyIsANewSongNotAMove) {
    LibraryDatabase db(":memory:");
    Phone phone;
    phone.put("/m/a.mp3", "aaa", "Alpha");
    scan(db, phone);
    phone.put("/m/copy/a.mp3", "aaa", "Alpha");  // the original is still there
    const ScanSummary s = scan(db, phone);
    EXPECT_EQ(s.added, 1);
    EXPECT_EQ(s.moved, 0);
    EXPECT_EQ(db.trackCount(), 2);
}

TEST(LibrarySyncTest, TwoMovedCopiesOfOneSongMapOntoTheirTwoRows) {
    LibraryDatabase db(":memory:");
    Phone phone;
    phone.put("/m/1/a.mp3", "aaa", "Alpha");
    phone.put("/m/2/a.mp3", "aaa", "Alpha");
    scan(db, phone);
    db.setLiked("/m/1/a.mp3", true);
    phone.move("/m/1/a.mp3", "/n/1/a.mp3");
    phone.move("/m/2/a.mp3", "/n/2/a.mp3");
    const ScanSummary s = scan(db, phone);
    EXPECT_EQ(s.moved, 2);
    EXPECT_EQ(db.trackCount(), 2);
    EXPECT_EQ(s.added, 0);
}

TEST(LibrarySyncTest, ASongFromBeforeFingerprintsGetsOneOnTheNextScanSoAMoveIsRecognisedLater) {
    LibraryDatabase db(":memory:");
    Phone phone;
    phone.put("/m/a.mp3", "aaa", "Alpha");
    scan(db, phone);
    // Pretend the row came from the old schema: no fingerprint.
    db.setFingerprint(db.track("/m/a.mp3")->id, "");
    ASSERT_TRUE(db.track("/m/a.mp3")->fingerprint.empty());
    scan(db, phone);  // unchanged file, but the fingerprint is filled in
    EXPECT_EQ(db.track("/m/a.mp3")->fingerprint, "fp:aaa");
    phone.move("/m/a.mp3", "/m/z.mp3");
    EXPECT_EQ(scan(db, phone).moved, 1);
}

// ------------------------------------------------------------------ nothing is deleted

TEST(LibrarySyncTest, AMissingFileIsMarkedUnavailableNotDeleted) {
    LibraryDatabase db(":memory:");
    Phone phone;
    phone.put("/m/a.mp3", "aaa", "Alpha");
    phone.put("/m/b.mp3", "bbb", "Beta");
    scan(db, phone);
    db.setLiked("/m/b.mp3", true);
    phone.files.erase("/m/b.mp3");
    const ScanSummary s = scan(db, phone);
    EXPECT_EQ(s.missing, 1);
    EXPECT_EQ(db.trackCount(), 2);
    const auto b = db.track("/m/b.mp3");
    ASSERT_TRUE(b.has_value());
    EXPECT_FALSE(b->available);
    EXPECT_TRUE(b->liked);
    EXPECT_EQ(db.unavailableCount(), 1);
}

TEST(LibrarySyncTest, ASongThatComesBackIsAvailableAgainWithItsLikes) {
    LibraryDatabase db(":memory:");
    Phone phone;
    phone.put("/m/a.mp3", "aaa", "Alpha");
    phone.put("/m/b.mp3", "bbb", "Beta");
    scan(db, phone);
    db.setLiked("/m/b.mp3", true);
    const Phone::File b = phone.files["/m/b.mp3"];
    phone.files.erase("/m/b.mp3");
    scan(db, phone);
    phone.files["/m/b.mp3"] = b;  // the SD card is back
    const ScanSummary s = scan(db, phone);
    EXPECT_EQ(s.missing, 0);
    EXPECT_TRUE(db.track("/m/b.mp3")->available);
    EXPECT_TRUE(db.track("/m/b.mp3")->liked);
}

TEST(LibrarySyncTest, AnEmptyListingChangesNothing) {
    LibraryDatabase db(":memory:");
    Phone phone;
    phone.put("/m/a.mp3", "aaa", "Alpha");
    scan(db, phone);
    const std::vector<ScanEntry> none;
    const ScanSummary s = scan(db, phone, &none);  // e.g. the permission was taken away
    EXPECT_EQ(s.missing, 0);
    EXPECT_TRUE(db.track("/m/a.mp3")->available);
}

TEST(LibrarySyncTest, ACancelledScanLeavesAvailabilityAlone) {
    LibraryDatabase db(":memory:");
    Phone phone;
    phone.put("/m/a.mp3", "aaa", "Alpha");
    phone.put("/m/b.mp3", "bbb", "Beta");
    scan(db, phone);
    std::atomic<int> processed{0};
    const std::atomic<bool> cancel{true};
    const std::vector<ScanEntry> half{phone.listing()[0]};
    const ScanSummary s = syncLibrary(db, half, phone.hooks(), processed, cancel);
    EXPECT_TRUE(s.cancelled);
    EXPECT_EQ(s.missing, 0);
    EXPECT_EQ(db.unavailableCount(), 0);
}

TEST(LibrarySyncTest, AnUnreadableFileIsCountedAndStoresNoRow) {
    LibraryDatabase db(":memory:");
    Phone phone;
    phone.put("/m/a.mp3", "aaa", "Alpha");
    phone.put("/m/notes.mp3", "zzz", "Not music");
    phone.files["/m/notes.mp3"].readable = false;
    const ScanSummary s = scan(db, phone);
    EXPECT_EQ(s.added, 1);
    EXPECT_EQ(s.failed, 1);
    EXPECT_EQ(db.trackCount(), 1);
}

TEST(LibrarySyncTest, ProgressCountsEveryEntry) {
    LibraryDatabase db(":memory:");
    Phone phone;
    for (int i = 0; i < 450; ++i) phone.put("/m/" + std::to_string(i) + ".mp3", "c" + std::to_string(i), "T" + std::to_string(i));
    std::atomic<int> processed{0};
    const std::atomic<bool> cancel{false};
    const ScanSummary s = syncLibrary(db, phone.listing(), phone.hooks(), processed, cancel);
    EXPECT_EQ(s.added, 450);
    EXPECT_EQ(processed.load(), 450);  // across the 200-song transactions
}

// ------------------------------------------------------------------ what the app sees

TEST(LibrarySyncTest, UnavailableSongsAreFlaggedInTheListsButLeaveTheShelvesAndSearch) {
    LibraryDatabase db(":memory:");
    Phone phone;
    phone.put("/m/a.mp3", "aaa", "Alpha");
    phone.put("/m/b.mp3", "bbb", "Beta");
    scan(db, phone);
    phone.files.erase("/m/b.mp3");
    scan(db, phone);
    const auto songs = lyric_mobile::parseJson(lyric_mobile::libraryCall(db, R"({"op":"songs","limit":10})"));
    ASSERT_TRUE(songs.has_value());
    bool sawUnavailable = false;
    for (const auto& t : songs->find("tracks")->array) {
        if (t.str("path") == "/m/b.mp3") {
            sawUnavailable = true;
            EXPECT_FALSE(t.flag("available", true));
        }
    }
    EXPECT_TRUE(sawUnavailable);
    EXPECT_EQ(lyric_mobile::libraryCall(db, R"({"op":"search","q":"beta"})").find("Beta") != std::string::npos &&
                  lyric_mobile::libraryCall(db, R"({"op":"search","q":"beta"})").find("\"tracks\":[]") == std::string::npos,
              false);
    EXPECT_EQ(lyric_mobile::libraryCall(db, R"({"op":"home"})").find("/m/b.mp3"), std::string::npos);
}

// ------------------------------------------------------------------ the schema upgrade

namespace {
// Builds a database exactly as the app had it before schema version 1, with one liked song in a playlist.
void makeVersion0(const std::string& path) {
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open(path.c_str(), &raw), SQLITE_OK);
    const char* sql =
        "PRAGMA journal_mode=WAL;"
        "CREATE TABLE tracks(id INTEGER PRIMARY KEY, path TEXT UNIQUE NOT NULL, title TEXT NOT NULL DEFAULT '',"
        " artist TEXT NOT NULL DEFAULT '', album TEXT NOT NULL DEFAULT '', album_artist TEXT NOT NULL DEFAULT '',"
        " genre TEXT NOT NULL DEFAULT '', year INTEGER NOT NULL DEFAULT 0, track_no INTEGER NOT NULL DEFAULT 0,"
        " duration REAL NOT NULL DEFAULT 0, mtime INTEGER NOT NULL DEFAULT 0, size INTEGER NOT NULL DEFAULT 0,"
        " added_at INTEGER NOT NULL DEFAULT 0, last_played INTEGER NOT NULL DEFAULT 0,"
        " play_count INTEGER NOT NULL DEFAULT 0, liked INTEGER NOT NULL DEFAULT 0,"
        " search_key TEXT NOT NULL DEFAULT '', title_key TEXT NOT NULL DEFAULT '',"
        " artist_key TEXT NOT NULL DEFAULT '', album_key TEXT NOT NULL DEFAULT '');"
        "CREATE TABLE folders(path TEXT PRIMARY KEY);"
        "CREATE TABLE playlists(id INTEGER PRIMARY KEY, name TEXT NOT NULL, created_at INTEGER NOT NULL);"
        "CREATE TABLE playlist_tracks(playlist_id INTEGER NOT NULL REFERENCES playlists(id) ON DELETE CASCADE,"
        " track_id INTEGER NOT NULL REFERENCES tracks(id) ON DELETE CASCADE, position INTEGER NOT NULL,"
        " PRIMARY KEY(playlist_id, track_id));"
        "CREATE TABLE searches(q TEXT PRIMARY KEY, at INTEGER NOT NULL);"
        "INSERT INTO tracks(id,path,title,artist,album,duration,liked,play_count,title_key,search_key)"
        " VALUES(7,'/old/a.mp3','Alpha','Art','Alb',200,1,5,'alpha','alpha art alb');"
        "INSERT INTO playlists(id,name,created_at) VALUES(3,'Mine',1);"
        "INSERT INTO playlist_tracks VALUES(3,7,0);";
    char* error = nullptr;
    ASSERT_EQ(sqlite3_exec(raw, sql, nullptr, nullptr, &error), SQLITE_OK) << (error ? error : "");
    sqlite3_close(raw);
}
}  // namespace

TEST(LibraryMigrationTest, AnOldDatabaseIsUpgradedInPlaceAndKeepsEverything) {
    const std::string path = tempPath("lyric_migrate_old.db");
    makeVersion0(path);
    {
        LibraryDatabase db(path);
        ASSERT_TRUE(db.isOpen());
        EXPECT_EQ(db.schemaVersion(), 2);
        const auto t = db.track("/old/a.mp3");
        ASSERT_TRUE(t.has_value());
        EXPECT_EQ(t->id, 7);
        EXPECT_TRUE(t->liked);
        EXPECT_EQ(t->playCount, 5);
        EXPECT_TRUE(t->available);
        EXPECT_TRUE(t->fingerprint.empty());
        ASSERT_EQ(db.playlistTracks(3).size(), 1u);
        EXPECT_TRUE(db.playlistTracks(3)[0].available);
    }
    EXPECT_TRUE(std::filesystem::exists(path + ".before-v1"));  // the copy made before changing anything
    {
        LibraryDatabase again(path);  // opening again does not migrate twice
        EXPECT_EQ(again.schemaVersion(), 2);
        EXPECT_EQ(again.trackCount(), 1);
    }
}

TEST(LibraryMigrationTest, TheBackupIsTheOldDatabaseUntouched) {
    const std::string path = tempPath("lyric_migrate_backup.db");
    makeVersion0(path);
    { LibraryDatabase db(path); }
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open((path + ".before-v1").c_str(), &raw), SQLITE_OK);
    sqlite3_stmt* st = nullptr;
    ASSERT_EQ(sqlite3_prepare_v2(raw, "PRAGMA user_version", -1, &st, nullptr), SQLITE_OK);
    ASSERT_EQ(sqlite3_step(st), SQLITE_ROW);
    EXPECT_EQ(sqlite3_column_int(st, 0), 0);  // still the old version
    sqlite3_finalize(st);
    ASSERT_EQ(sqlite3_prepare_v2(raw, "SELECT COUNT(*) FROM tracks", -1, &st, nullptr), SQLITE_OK);
    ASSERT_EQ(sqlite3_step(st), SQLITE_ROW);
    EXPECT_EQ(sqlite3_column_int(st, 0), 1);
    sqlite3_finalize(st);
    sqlite3_close(raw);
}

TEST(LibraryMigrationTest, ANewDatabaseStartsAtTheCurrentVersionWithoutABackup) {
    const std::string path = tempPath("lyric_migrate_new.db");
    {
        LibraryDatabase db(path);
        ASSERT_TRUE(db.isOpen());
        EXPECT_EQ(db.schemaVersion(), 2);
    }
    EXPECT_FALSE(std::filesystem::exists(path + ".before-v1"));
}

TEST(LibraryMigrationTest, AMigratedDatabaseCanBeScannedAndSeesAMove) {
    const std::string path = tempPath("lyric_migrate_scan.db");
    makeVersion0(path);
    LibraryDatabase db(path);
    Phone phone;
    phone.put("/old/a.mp3", "aaa", "Alpha");
    scan(db, phone);  // unchanged stamp? the old row has size 0 and mtime 0, so it is read again and updated
    EXPECT_EQ(db.track("/old/a.mp3")->fingerprint, "fp:aaa");
    phone.move("/old/a.mp3", "/new/a.mp3");
    EXPECT_EQ(scan(db, phone).moved, 1);
    EXPECT_EQ(db.track("/new/a.mp3")->id, 7);
    EXPECT_TRUE(db.track("/new/a.mp3")->liked);
}

// ------------------------------------------------------------------ playlist order

TEST(LibraryPlaylistOrderTest, ReorderChangesTheOrderAndNothingElse) {
    LibraryDatabase db(":memory:");
    for (const char* n : {"a", "b", "c", "d"}) {
        LibraryTrack t;
        t.path = std::string("/m/") + n + ".mp3";
        t.title = n;
        db.upsertTrack(t);
    }
    const auto id = db.createPlaylist("P");
    for (const char* n : {"a", "b", "c", "d"}) db.addToPlaylist(id, std::string("/m/") + n + ".mp3");
    ASSERT_TRUE(db.reorderPlaylist(id, {"/m/d.mp3", "/m/b.mp3", "/m/a.mp3", "/m/c.mp3"}));
    const auto tracks = db.playlistTracks(id);
    ASSERT_EQ(tracks.size(), 4u);
    EXPECT_EQ(tracks[0].path, "/m/d.mp3");
    EXPECT_EQ(tracks[1].path, "/m/b.mp3");
    EXPECT_EQ(tracks[2].path, "/m/a.mp3");
    EXPECT_EQ(tracks[3].path, "/m/c.mp3");
}

TEST(LibraryPlaylistOrderTest, ABadOrderIsRefusedAndChangesNothing) {
    LibraryDatabase db(":memory:");
    for (const char* n : {"a", "b", "c"}) {
        LibraryTrack t;
        t.path = std::string("/m/") + n + ".mp3";
        db.upsertTrack(t);
    }
    const auto id = db.createPlaylist("P");
    for (const char* n : {"a", "b", "c"}) db.addToPlaylist(id, std::string("/m/") + n + ".mp3");
    EXPECT_FALSE(db.reorderPlaylist(id, {"/m/a.mp3", "/m/b.mp3"}));                      // a song missing
    EXPECT_FALSE(db.reorderPlaylist(id, {"/m/a.mp3", "/m/b.mp3", "/m/c.mp3", "/m/x"}));  // an extra song
    EXPECT_FALSE(db.reorderPlaylist(id, {"/m/a.mp3", "/m/a.mp3", "/m/b.mp3"}));          // a repeat
    EXPECT_FALSE(db.reorderPlaylist(id, {"/m/a.mp3", "/m/b.mp3", "/m/zzz.mp3"}));        // not a member
    const auto tracks = db.playlistTracks(id);
    EXPECT_EQ(tracks[0].path, "/m/a.mp3");
    EXPECT_EQ(tracks[2].path, "/m/c.mp3");
}

TEST(LibraryPlaylistOrderTest, TheRpcReordersAndTheSongIndexListsLetters) {
    LibraryDatabase db(":memory:");
    for (const char* title : {"apple", "Avocado", "banana", "Cherry", "123 song", "cranberry"}) {
        LibraryTrack t;
        t.path = std::string("/m/") + title + ".mp3";
        t.title = title;
        db.upsertTrack(t);
    }
    const auto index = lyric_mobile::parseJson(lyric_mobile::libraryCall(db, R"({"op":"song_index"})"));
    ASSERT_TRUE(index.has_value());
    std::map<std::string, std::int64_t> starts;
    for (const auto& l : index->find("letters")->array) starts[l.str("letter")] = l.integer("offset");
    EXPECT_EQ(starts.size(), 4u);
    EXPECT_EQ(starts["#"], 0);
    EXPECT_EQ(starts["A"], 1);
    EXPECT_EQ(starts["B"], 3);
    EXPECT_EQ(starts["C"], 4);

    const auto id = db.createPlaylist("P");
    db.addToPlaylist(id, "/m/apple.mp3");
    db.addToPlaylist(id, "/m/banana.mp3");
    const std::string answer = lyric_mobile::libraryCall(
        db, "{\"op\":\"playlist_reorder\",\"id\":" + std::to_string(id) + ",\"paths\":[\"/m/banana.mp3\",\"/m/apple.mp3\"]}");
    EXPECT_NE(answer.find("\"ok\":true"), std::string::npos);
    EXPECT_EQ(db.playlistTracks(id)[0].path, "/m/banana.mp3");
    EXPECT_NE(lyric_mobile::libraryCall(db, "{\"op\":\"playlist_reorder\",\"id\":" + std::to_string(id) + ",\"paths\":[\"/m/x\"]}").find("\"ok\":false"),
              std::string::npos);
}
