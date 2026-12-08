// Backup and restore: the container's integrity checks, and a real library going out and coming back.

#include "backup.hpp"
#include "json_min.hpp"

#include <gtest/gtest.h>
#include <sqlite3.h>

#include <cstdio>
#include <filesystem>
#include <string>

using lyric::core::LibraryDatabase;
using lyric::core::LibraryTrack;
using lyric_mobile::BackupFile;
using lyric_mobile::BackupInfo;
using lyric_mobile::backupCall;
using lyric_mobile::crc32;
using lyric_mobile::parseJson;
using lyric_mobile::readBackupFile;
using lyric_mobile::writeBackupFile;

namespace {

std::string tmp(const char* name) {
    const auto p = std::filesystem::temp_directory_path() / name;
    std::error_code ec;
    for (const char* ext : {"", ".tmp", ".snapshot.db", ".restore.db", "-wal", "-shm", ".before-v1"}) std::filesystem::remove(p.string() + ext, ec);
    return p.string();
}

std::string slurp(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    std::string out;
    char b[4096];
    std::size_t n;
    while (f && (n = std::fread(b, 1, sizeof b, f)) > 0) out.append(b, n);
    if (f) std::fclose(f);
    return out;
}

void spit(const std::string& path, const std::string& bytes) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    std::fwrite(bytes.data(), 1, bytes.size(), f);
    std::fclose(f);
}

LibraryTrack song(const std::string& path, const std::string& title) {
    LibraryTrack t;
    t.path = path;
    t.title = title;
    t.artist = "Artist";
    t.album = "Album";
    t.durationSeconds = 200;
    return t;
}

bool ok(const std::string& a) { return a.find("\"ok\":true") != std::string::npos; }

}  // namespace

TEST(BackupContainerTest, TheChecksumIsTheStandardCrc32) {
    EXPECT_EQ(crc32("123456789"), 0xCBF43926u);
    EXPECT_EQ(crc32(""), 0u);
}

TEST(BackupContainerTest, FilesComeBackExactlyIncludingBinaryAndNewlines) {
    const std::string path = tmp("lyric_bk_roundtrip.lyricbackup");
    BackupInfo info;
    info.createdAt = 1234;
    info.songs = 3;
    const std::string binary("\x00\x01\xFF\n\nCRC 00000000\n\x7F", 17);
    std::string error;
    ASSERT_TRUE(writeBackupFile(path, info, {BackupFile{"a.bin", binary}, BackupFile{"empty", ""}, BackupFile{"b.txt", "hello"}}, error)) << error;
    BackupInfo back;
    std::vector<BackupFile> files;
    ASSERT_TRUE(readBackupFile(path, back, files, error)) << error;
    EXPECT_EQ(back.createdAt, 1234);
    EXPECT_EQ(back.songs, 3);
    ASSERT_EQ(files.size(), 3u);
    EXPECT_EQ(files[0].bytes, binary);
    EXPECT_EQ(files[1].bytes, "");
    EXPECT_EQ(files[2].bytes, "hello");
    EXPECT_FALSE(std::filesystem::exists(path + ".tmp"));
}

TEST(BackupContainerTest, EveryKindOfDamageIsRefused) {
    const std::string path = tmp("lyric_bk_damage.lyricbackup");
    std::string error;
    ASSERT_TRUE(writeBackupFile(path, BackupInfo{}, {BackupFile{"library.db", std::string(5000, 'x')}}, error));
    const std::string good = slurp(path);
    BackupInfo info;
    std::vector<BackupFile> files;

    std::string flipped = good;
    flipped[good.size() / 2] ^= 0x01;  // one changed bit in the middle
    spit(path, flipped);
    EXPECT_FALSE(readBackupFile(path, info, files, error));
    EXPECT_NE(error.find("damaged"), std::string::npos) << error;

    spit(path, good.substr(0, good.size() - 40));  // cut short
    EXPECT_FALSE(readBackupFile(path, info, files, error));

    spit(path, "not a backup at all");
    EXPECT_FALSE(readBackupFile(path, info, files, error));
    EXPECT_NE(error.find("not a Lyric backup"), std::string::npos);

    spit(path, "");
    EXPECT_FALSE(readBackupFile(path, info, files, error));

    EXPECT_FALSE(readBackupFile(tmp("lyric_bk_does_not_exist"), info, files, error));
    EXPECT_TRUE(files.empty());

    spit(path, good);  // and the good one still reads
    EXPECT_TRUE(readBackupFile(path, info, files, error));
}

TEST(BackupTest, ALibraryGoesOutAndComesBackWithEverythingItHad) {
    LibraryDatabase db(":memory:");
    db.upsertTrack(song("/m/a.mp3", "Alpha"));
    db.upsertTrack(song("/m/b.mp3", "Beta"));
    db.setLiked("/m/a.mp3", true);
    db.recordPlay("/m/a.mp3");
    const auto playlist = db.createPlaylist("Road trip");
    db.addToPlaylist(playlist, "/m/b.mp3");
    db.addToPlaylist(playlist, "/m/a.mp3");
    db.setTasteExclusion("artist", "Boring Band", "exclude", 0, 100);

    const std::string path = tmp("lyric_bk_full.lyricbackup");
    const std::string made = backupCall(db, "{\"op\":\"create\",\"path\":\"" + path + "\",\"extras\":{\"sound.json\":\"{\\\"loudness\\\":\\\"night\\\"}\"},\"now\":777}");
    ASSERT_TRUE(ok(made)) << made;
    EXPECT_TRUE(std::filesystem::exists(path));
    EXPECT_FALSE(std::filesystem::exists(path + ".snapshot.db"));  // no leftovers

    const auto info = parseJson(backupCall(db, "{\"op\":\"inspect\",\"path\":\"" + path + "\"}"));
    ASSERT_TRUE(info.has_value());
    EXPECT_EQ(info->integer("createdAt"), 777);
    EXPECT_EQ(info->integer("songs"), 2);
    EXPECT_EQ(info->integer("playlists"), 1);
    EXPECT_EQ(info->integer("liked"), 1);

    // Wreck the library, then restore.
    db.removeTracksNotIn("/nowhere", {});  // removes tracks under the folder only: nothing here is under it
    db.upsertTrack(song("/m/new.mp3", "New since the backup"));
    db.setLiked("/m/a.mp3", false);
    db.deletePlaylist(playlist);
    db.removeTasteExclusion("artist", "Boring Band");

    const auto restored = parseJson(backupCall(db, "{\"op\":\"restore\",\"path\":\"" + path + "\"}"));
    ASSERT_TRUE(restored.has_value());
    EXPECT_TRUE(restored->flag("ok"));
    EXPECT_EQ(restored->integer("songs"), 2);  // the song added after the backup is gone: that is what restoring means
    EXPECT_FALSE(db.track("/m/new.mp3").has_value());
    EXPECT_TRUE(db.track("/m/a.mp3")->liked);
    EXPECT_EQ(db.track("/m/a.mp3")->playCount, 1);
    ASSERT_EQ(db.playlists().size(), 1u);
    EXPECT_EQ(db.playlists()[0].name, "Road trip");
    const auto tracks = db.playlistTracks(db.playlists()[0].id);
    ASSERT_EQ(tracks.size(), 2u);
    EXPECT_EQ(tracks[0].path, "/m/b.mp3");  // the order too
    EXPECT_EQ(db.tasteExclusions(200).size(), 1u);
    EXPECT_EQ(restored->find("extras")->str("sound.json"), "{\"loudness\":\"night\"}");
    EXPECT_FALSE(std::filesystem::exists(path + ".restore.db"));
}

TEST(BackupTest, ADamagedBackupChangesNothing) {
    LibraryDatabase db(":memory:");
    db.upsertTrack(song("/m/a.mp3", "Alpha"));
    const std::string path = tmp("lyric_bk_bad.lyricbackup");
    ASSERT_TRUE(ok(backupCall(db, "{\"op\":\"create\",\"path\":\"" + path + "\"}")));
    std::string bytes = slurp(path);
    bytes[bytes.size() / 3] ^= 0x10;
    spit(path, bytes);
    db.upsertTrack(song("/m/b.mp3", "Beta"));
    const std::string answer = backupCall(db, "{\"op\":\"restore\",\"path\":\"" + path + "\"}");
    EXPECT_FALSE(ok(answer));
    EXPECT_EQ(db.trackCount(), 2);  // untouched
}

TEST(BackupTest, AFileThatIsNotALibraryIsRefusedAndNothingChanges) {
    LibraryDatabase db(":memory:");
    db.upsertTrack(song("/m/a.mp3", "Alpha"));
    const std::string path = tmp("lyric_bk_notlib.lyricbackup");
    std::string error;
    ASSERT_TRUE(writeBackupFile(path, BackupInfo{}, {BackupFile{"library.db", "this is not an sqlite file"}}, error));
    const std::string answer = backupCall(db, "{\"op\":\"restore\",\"path\":\"" + path + "\"}");
    EXPECT_FALSE(ok(answer));
    EXPECT_NE(answer.find("nothing was changed"), std::string::npos);
    EXPECT_EQ(db.trackCount(), 1);
    ASSERT_TRUE(writeBackupFile(path, BackupInfo{}, {BackupFile{"sound.json", "{}"}}, error));  // no library inside
    EXPECT_FALSE(ok(backupCall(db, "{\"op\":\"restore\",\"path\":\"" + path + "\"}")));
}

TEST(BackupTest, ABackupMadeByAnOlderVersionIsUpgradedWhenRestored) {
    // A library exactly as version 0 of the app had it (no fingerprint, no taste table).
    const std::string old = tmp("lyric_bk_old.db");
    {
        sqlite3* raw = nullptr;
        ASSERT_EQ(sqlite3_open(old.c_str(), &raw), SQLITE_OK);
        const char* sql =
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
            "CREATE TABLE playlist_tracks(playlist_id INTEGER NOT NULL, track_id INTEGER NOT NULL, position INTEGER NOT NULL,"
            " PRIMARY KEY(playlist_id, track_id));"
            "CREATE TABLE searches(q TEXT PRIMARY KEY, at INTEGER NOT NULL);"
            "INSERT INTO tracks(id,path,title,liked) VALUES(1,'/old/x.mp3','Old song',1);";
        ASSERT_EQ(sqlite3_exec(raw, sql, nullptr, nullptr, nullptr), SQLITE_OK);
        sqlite3_close(raw);
    }
    const std::string path = tmp("lyric_bk_fromold.lyricbackup");
    std::string error;
    ASSERT_TRUE(writeBackupFile(path, BackupInfo{}, {BackupFile{"library.db", slurp(old)}}, error));
    LibraryDatabase db(":memory:");
    ASSERT_TRUE(ok(backupCall(db, "{\"op\":\"restore\",\"path\":\"" + path + "\"}")));
    EXPECT_EQ(db.schemaVersion(), 2);
    ASSERT_TRUE(db.track("/old/x.mp3").has_value());
    EXPECT_TRUE(db.track("/old/x.mp3")->liked);
    EXPECT_TRUE(db.track("/old/x.mp3")->available);
    EXPECT_TRUE(db.setTasteExclusion("artist", "A", "exclude", 0, 1));  // the new table exists
}

TEST(BackupTest, BadRequestsAreAnswered) {
    LibraryDatabase db(":memory:");
    EXPECT_FALSE(ok(backupCall(db, "nope")));
    EXPECT_FALSE(ok(backupCall(db, "{\"op\":\"create\"}")));
    EXPECT_FALSE(ok(backupCall(db, "{\"op\":\"fly\",\"path\":\"" + tmp("lyric_bk_x") + "\"}")));
    EXPECT_FALSE(ok(backupCall(db, "{\"op\":\"create\",\"path\":\"/no/such/folder/x.lyricbackup\"}")));
}
