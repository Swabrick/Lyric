#include "Lyric/core/LibraryDatabase.hpp"
#include "Lyric/core/LibraryScanner.hpp"
#include "Lyric/core/MediaMetadata.hpp"
#include "Lyric/core/PathUtil.hpp"
#include "Lyric/core/TextFold.hpp"
#include "support/TaggedWav.hpp"
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <set>
#include <thread>

using namespace lyric::core;
namespace fs = std::filesystem;

namespace {

LibraryTrack make(const std::string& path, const std::string& title, const std::string& artist,
                  const std::string& album, int trackNo = 0, int year = 0, const std::string& albumArtist = "") {
    LibraryTrack t;
    t.path = path;
    t.title = title;
    t.artist = artist;
    t.album = album;
    t.albumArtist = albumArtist;
    t.trackNumber = trackNo;
    t.year = year;
    t.durationSeconds = 200.0;
    return t;
}

struct TempDir {
    fs::path dir;
    explicit TempDir(const std::string& name) : dir(fs::temp_directory_path() / name) {
        fs::remove_all(dir);
        fs::create_directories(dir);
    }
    ~TempDir() { fs::remove_all(dir); }
};

} // namespace

// ---------------------------------------------------------------- text folding

TEST(TextFoldTest, LowercasesAndStripsAccents) {
    EXPECT_EQ(foldForSearch("Beyoncé"), "beyonce");
    EXPECT_EQ(foldForSearch("BJÖRK – Hyperballad"), "bjork – hyperballad");
    EXPECT_EQ(foldForSearch("Mötley Crüe"), "motley crue");
    EXPECT_EQ(foldForSearch("Łódź Śląsk"), "lodz slask");
    EXPECT_EQ(foldForSearch("Straße Æon Ørsted"), "strase aon orsted");
}

TEST(TextFoldTest, LeavesOtherScriptsAlone) {
    EXPECT_EQ(foldForSearch("夜に駆ける"), "夜に駆ける");
    EXPECT_EQ(foldForSearch("Привет"), "Привет");
}

TEST(TextFoldTest, SplitsIntoWordTokens) {
    EXPECT_EQ(searchTokens("  Chill & Focus--2024 "), (std::vector<std::string>{"chill", "focus", "2024"}));
    EXPECT_EQ(searchTokens("Beyoncé"), (std::vector<std::string>{"beyonce"}));
    EXPECT_TRUE(searchTokens("  ,. ").empty());
    EXPECT_EQ(searchTokens("夜に駆ける night"), (std::vector<std::string>{"夜に駆ける", "night"}));
}

TEST(TextFoldTest, InvalidUtf8DoesNotCrash) {
    const std::string bad = std::string("ab\xC3") + "cd\xFF\xFE" + "e";
    EXPECT_NO_THROW(foldForSearch(bad));
    EXPECT_FALSE(searchTokens(bad).empty());
}

// ---------------------------------------------------------------- paths

TEST(PathUtilTest, Utf8RoundTripsThroughAFilesystemPath) {
    const std::string name = "/tmp/Café del Mar/夜に駆ける – Beyoncé.mp3";
    EXPECT_EQ(pathToUtf8(pathFromUtf8(name)), name);
}

TEST(PathUtilTest, AnAudioFileWithNonAsciiFolderAndNameCanBeReadBack) {
    TempDir tmp("lyric_lib_unicode_path");
    const std::string path = lyric::testing::writeTaggedWav(tmp.dir / "Björk – Vespertine" / "夜に駆ける.wav",
                                                            {.title = "Hyperballad", .artist = "Björk", .album = "Post"});
    const auto meta = readMetadata(path);
    ASSERT_TRUE(meta);
    EXPECT_EQ(meta->title, "Hyperballad");
    EXPECT_EQ(meta->artist, "Björk");
}

// ---------------------------------------------------------------- database

TEST(LibraryDatabaseTest, OpensInMemoryAndStartsEmpty) {
    LibraryDatabase db(":memory:");
    ASSERT_TRUE(db.isOpen());
    EXPECT_EQ(db.trackCount(), 0);
    EXPECT_TRUE(db.allTracks().empty());
    EXPECT_TRUE(db.folders().empty());
}

TEST(LibraryDatabaseTest, UpsertInsertsThenUpdatesByPathKeepingPlayStats) {
    LibraryDatabase db(":memory:");
    db.upsertTrack(make("/m/a.mp3", "Old Title", "Artist", "Album"));
    db.recordPlay("/m/a.mp3");
    db.recordPlay("/m/a.mp3");
    db.setLiked("/m/a.mp3", true);
    const auto before = db.track("/m/a.mp3");
    ASSERT_TRUE(before);

    LibraryTrack updated = make("/m/a.mp3", "New Title", "Artist", "Album");
    db.upsertTrack(updated);

    EXPECT_EQ(db.trackCount(), 1);
    const auto after = db.track("/m/a.mp3");
    ASSERT_TRUE(after);
    EXPECT_EQ(after->title, "New Title");
    EXPECT_EQ(after->playCount, 2);
    EXPECT_TRUE(after->liked);
    EXPECT_EQ(after->addedAt, before->addedAt);
}

TEST(LibraryDatabaseTest, SearchRequiresEveryWordAndIgnoresCaseAndAccents) {
    LibraryDatabase db(":memory:");
    db.upsertTrack(make("/m/1.mp3", "Halo", "Beyoncé", "I Am... Sasha Fierce"));
    db.upsertTrack(make("/m/2.mp3", "Hello", "Adele", "25"));
    db.upsertTrack(make("/m/3.mp3", "Midnight Lofi", "Idealism", "The Midnight"));

    EXPECT_EQ(db.search("beyonce").tracks.size(), 1u);
    EXPECT_EQ(db.search("BEYONCÉ halo").tracks.size(), 1u);
    EXPECT_EQ(db.search("halo adele").tracks.size(), 0u);       // words must all match
    EXPECT_EQ(db.search("mid lofi").tracks.size(), 1u);          // partial words work
    EXPECT_EQ(db.search("midnight").tracks.size(), 1u);          // title or album
    EXPECT_TRUE(db.search("").tracks.empty());
    EXPECT_TRUE(db.search("   ").tracks.empty());
}

TEST(LibraryDatabaseTest, SearchIsByWordsSoWildcardCharactersMeanNothing) {
    LibraryDatabase db(":memory:");
    db.upsertTrack(make("/m/1.mp3", "100% Pure", "A", "X"));
    db.upsertTrack(make("/m/2.mp3", "Other", "B", "Y"));
    EXPECT_EQ(db.search("100%").tracks.size(), 1u);   // the word "100" matches
    EXPECT_TRUE(db.search("%").tracks.empty());        // no words: finds nothing, rather than everything
    EXPECT_TRUE(db.search("_").tracks.empty());
    EXPECT_TRUE(db.search("%%%").tracks.empty());
}

TEST(LibraryDatabaseTest, SearchPutsTitleMatchesAheadOfOthers) {
    LibraryDatabase db(":memory:");
    db.upsertTrack(make("/m/1.mp3", "Something Else", "Love Band", "A"));
    db.upsertTrack(make("/m/2.mp3", "Love Story", "Taylor", "B"));
    const auto results = db.search("love");
    ASSERT_EQ(results.tracks.size(), 2u);
    EXPECT_EQ(results.tracks[0].title, "Love Story");
}

TEST(LibraryDatabaseTest, SearchFindsArtistsAndAlbumsToo) {
    LibraryDatabase db(":memory:");
    db.upsertTrack(make("/m/1.mp3", "Song 1", "Lantier", "Ocean Eyes", 1, 2022));
    db.upsertTrack(make("/m/2.mp3", "Song 2", "Lantier", "Ocean Eyes", 2, 2022));
    db.upsertTrack(make("/m/3.mp3", "Song 3", "Nujabes", "Modal Soul", 1, 2005));

    const auto byArtist = db.search("lantier");
    ASSERT_EQ(byArtist.artists.size(), 1u);
    EXPECT_EQ(byArtist.artists[0].name, "Lantier");
    EXPECT_EQ(byArtist.artists[0].trackCount, 2);

    const auto byAlbum = db.search("modal");
    ASSERT_EQ(byAlbum.albums.size(), 1u);
    EXPECT_EQ(byAlbum.albums[0].album, "Modal Soul");
    EXPECT_EQ(byAlbum.albums[0].artist, "Nujabes");
    EXPECT_EQ(byAlbum.albums[0].year, 2005);
}

TEST(LibraryDatabaseTest, AlbumsGroupByAlbumAndAlbumArtistAndPreferTheAlbumArtist) {
    LibraryDatabase db(":memory:");
    db.upsertTrack(make("/m/1.mp3", "A", "Guest One", "Compilation", 1, 2020, "Various"));
    db.upsertTrack(make("/m/2.mp3", "B", "Guest Two", "Compilation", 2, 2020, "Various"));
    db.upsertTrack(make("/m/3.mp3", "C", "Solo", "Compilation", 1, 2019));  // a different album with the same name

    const auto albums = db.albums();
    ASSERT_EQ(albums.size(), 2u);
    int variousTracks = 0;
    for (const auto& a : albums) {
        if (a.artist == "Various") variousTracks = a.trackCount;
    }
    EXPECT_EQ(variousTracks, 2);
    EXPECT_EQ(db.tracksOfAlbum("Compilation", "Various").size(), 2u);
    EXPECT_EQ(db.tracksOfAlbum("Compilation", "Solo").size(), 1u);
}

TEST(LibraryDatabaseTest, ArtistsAreCountedAndTracksOfAnArtistAreInAlbumOrder) {
    LibraryDatabase db(":memory:");
    db.upsertTrack(make("/m/1.mp3", "Two", "X", "Alpha", 2));
    db.upsertTrack(make("/m/2.mp3", "One", "X", "Alpha", 1));
    db.upsertTrack(make("/m/3.mp3", "Solo", "X", "Beta", 1));
    db.upsertTrack(make("/m/4.mp3", "Other", "Y", "Gamma", 1));
    db.upsertTrack(make("/m/5.mp3", "No artist", "", "Delta", 1));

    const auto artists = db.artists();
    ASSERT_EQ(artists.size(), 2u);  // the untagged track has no artist row
    EXPECT_EQ(artists[0].name, "X");
    EXPECT_EQ(artists[0].trackCount, 3);
    EXPECT_EQ(artists[0].albumCount, 2);

    const auto tracks = db.tracksOfArtist("X");
    ASSERT_EQ(tracks.size(), 3u);
    EXPECT_EQ(tracks[0].title, "One");
    EXPECT_EQ(tracks[1].title, "Two");
    EXPECT_EQ(tracks[2].title, "Solo");
}

TEST(LibraryDatabaseTest, PlayHistoryDrivesRecentlyPlayedAndMostPlayed) {
    LibraryDatabase db(":memory:");
    db.upsertTrack(make("/m/1.mp3", "One", "A", "X"));
    db.upsertTrack(make("/m/2.mp3", "Two", "A", "X"));
    db.upsertTrack(make("/m/3.mp3", "Three", "A", "X"));
    EXPECT_TRUE(db.recentlyPlayed(10).empty());
    EXPECT_TRUE(db.mostPlayed(10).empty());

    db.recordPlay("/m/1.mp3");
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
    db.recordPlay("/m/2.mp3");
    db.recordPlay("/m/2.mp3");
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
    db.recordPlay("/m/1.mp3");

    const auto recent = db.recentlyPlayed(10);
    ASSERT_EQ(recent.size(), 2u);
    EXPECT_EQ(recent[0].path, "/m/1.mp3");  // played last
    const auto most = db.mostPlayed(10);
    ASSERT_EQ(most.size(), 2u);
    EXPECT_EQ(most[0].playCount, 2);
}

TEST(LibraryDatabaseTest, RecentlyAddedIsNewestFirst) {
    LibraryDatabase db(":memory:");
    db.upsertTrack(make("/m/old.mp3", "Old", "A", "X"));
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
    db.upsertTrack(make("/m/new.mp3", "New", "A", "X"));
    const auto recent = db.recentlyAdded(5);
    ASSERT_EQ(recent.size(), 2u);
    EXPECT_EQ(recent[0].title, "New");
}

TEST(LibraryDatabaseTest, LikesAreStoredAndListed) {
    LibraryDatabase db(":memory:");
    db.upsertTrack(make("/m/1.mp3", "One", "A", "X"));
    db.upsertTrack(make("/m/2.mp3", "Two", "A", "X"));
    EXPECT_EQ(db.likedCount(), 0);
    db.setLiked("/m/2.mp3", true);
    EXPECT_EQ(db.likedCount(), 1);
    ASSERT_EQ(db.likedTracks().size(), 1u);
    EXPECT_EQ(db.likedTracks()[0].title, "Two");
    db.setLiked("/m/2.mp3", false);
    EXPECT_EQ(db.likedCount(), 0);
}

TEST(LibraryDatabaseTest, PlaylistsCanBeCreatedFilledReorderedlessEditedAndDeleted) {
    LibraryDatabase db(":memory:");
    db.upsertTrack(make("/m/1.mp3", "One", "A", "X"));
    db.upsertTrack(make("/m/2.mp3", "Two", "A", "X"));
    db.upsertTrack(make("/m/3.mp3", "Three", "A", "X"));

    const auto id = db.createPlaylist("Road trip");
    ASSERT_GT(id, 0);
    EXPECT_TRUE(db.addToPlaylist(id, "/m/3.mp3"));
    EXPECT_TRUE(db.addToPlaylist(id, "/m/1.mp3"));
    EXPECT_FALSE(db.addToPlaylist(id, "/m/1.mp3"));        // already in it
    EXPECT_FALSE(db.addToPlaylist(id, "/m/missing.mp3"));  // not a library track

    auto tracks = db.playlistTracks(id);
    ASSERT_EQ(tracks.size(), 2u);
    EXPECT_EQ(tracks[0].title, "Three");  // in the order they were added
    EXPECT_EQ(tracks[1].title, "One");

    const auto lists = db.playlists();
    ASSERT_EQ(lists.size(), 1u);
    EXPECT_EQ(lists[0].name, "Road trip");
    EXPECT_EQ(lists[0].trackCount, 2);
    EXPECT_EQ(lists[0].coverPath, "/m/3.mp3");

    EXPECT_TRUE(db.renamePlaylist(id, "Roadtrip 2"));
    EXPECT_EQ(db.playlists()[0].name, "Roadtrip 2");
    EXPECT_TRUE(db.removeFromPlaylist(id, "/m/3.mp3"));
    EXPECT_EQ(db.playlistTracks(id).size(), 1u);
    EXPECT_TRUE(db.deletePlaylist(id));
    EXPECT_TRUE(db.playlists().empty());
    EXPECT_EQ(db.trackCount(), 3);  // deleting a playlist never deletes songs
}

TEST(LibraryDatabaseTest, DeletingATrackRemovesItFromPlaylists) {
    LibraryDatabase db(":memory:");
    db.upsertTrack(make("/lib/a/1.mp3", "One", "A", "X"));
    db.upsertTrack(make("/lib/a/2.mp3", "Two", "A", "X"));
    const auto id = db.createPlaylist("P");
    db.addToPlaylist(id, "/lib/a/1.mp3");
    db.addToPlaylist(id, "/lib/a/2.mp3");
    db.removeTracksNotIn("/lib/a", {"/lib/a/2.mp3"});
    ASSERT_EQ(db.playlistTracks(id).size(), 1u);
    EXPECT_EQ(db.playlistTracks(id)[0].title, "Two");
}

TEST(LibraryDatabaseTest, SearchHistoryIsRecentFirstDeduplicatedAndClearable) {
    LibraryDatabase db(":memory:");
    db.recordSearch("lofi");
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
    db.recordSearch("jazz");
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
    db.recordSearch("lofi");  // searched again: moves to the front, no duplicate
    EXPECT_EQ(db.recentSearches(10), (std::vector<std::string>{"lofi", "jazz"}));
    EXPECT_EQ(db.recentSearches(1).size(), 1u);
    db.clearSearches();
    EXPECT_TRUE(db.recentSearches(10).empty());
}

TEST(LibraryDatabaseTest, RemovingTracksOnlyTouchesThatFolderNotALookAlikeSibling) {
    LibraryDatabase db(":memory:");
    db.upsertTrack(make("/music/rock/1.mp3", "A", "X", "Y"));
    db.upsertTrack(make("/music/rock2/2.mp3", "B", "X", "Y"));  // shares a prefix, is NOT inside /music/rock
    EXPECT_EQ(db.removeTracksNotIn("/music/rock", {}), 1);
    EXPECT_EQ(db.trackCount(), 1);
    EXPECT_TRUE(db.track("/music/rock2/2.mp3"));
}

TEST(LibraryDatabaseTest, FoldersAreRememberedAndRemovingOneRemovesItsTracks) {
    LibraryDatabase db(":memory:");
    EXPECT_TRUE(db.addFolder("/music/a"));
    EXPECT_TRUE(db.addFolder("/music/a"));  // adding twice is harmless
    EXPECT_TRUE(db.addFolder("/music/b"));
    EXPECT_EQ(db.folders(), (std::vector<std::string>{"/music/a", "/music/b"}));
    db.upsertTrack(make("/music/a/1.mp3", "A", "X", "Y"));
    db.upsertTrack(make("/music/b/2.mp3", "B", "X", "Y"));
    EXPECT_TRUE(db.removeFolder("/music/a"));
    EXPECT_EQ(db.folders(), (std::vector<std::string>{"/music/b"}));
    EXPECT_EQ(db.trackCount(), 1);
}

TEST(LibraryDatabaseTest, DataSurvivesClosingAndReopeningAFile) {
    TempDir tmp("lyric_lib_reopen");
    const std::string file = pathToUtf8(tmp.dir / "library.sqlite3");
    {
        LibraryDatabase db(file);
        ASSERT_TRUE(db.isOpen());
        db.addFolder("/music");
        db.upsertTrack(make("/music/1.mp3", "One", "A", "X"));
        db.recordPlay("/music/1.mp3");
        db.setLiked("/music/1.mp3", true);
        db.createPlaylist("Keep me");
    }
    LibraryDatabase db(file);
    ASSERT_TRUE(db.isOpen());
    EXPECT_EQ(db.trackCount(), 1);
    EXPECT_EQ(db.track("/music/1.mp3")->playCount, 1);
    EXPECT_TRUE(db.track("/music/1.mp3")->liked);
    EXPECT_EQ(db.playlists().size(), 1u);
    EXPECT_EQ(db.folders().size(), 1u);
}

// ---------------------------------------------------------------- scanner

TEST(LibraryScannerTest, FindsTaggedFilesInNestedFoldersIncludingNonAsciiNames) {
    TempDir tmp("lyric_scan_basic");
    using lyric::testing::writeTaggedWav;
    writeTaggedWav(tmp.dir / "Lantier" / "Ocean Eyes" / "01 Intro.wav",
                   {.title = "Intro", .artist = "Lantier", .album = "Ocean Eyes", .year = 2022, .track = 1});
    writeTaggedWav(tmp.dir / "Lantier" / "Ocean Eyes" / "02 Wave.wav",
                   {.title = "Wave", .artist = "Lantier", .album = "Ocean Eyes", .year = 2022, .track = 2});
    writeTaggedWav(tmp.dir / "Björk" / "夜に駆ける.wav", {.title = "Hyperballad", .artist = "Björk", .album = "Post"});
    writeTaggedWav(tmp.dir / "notes.txt", {});  // not audio by extension: must be ignored
    std::ofstream(tmp.dir / "readme.txt") << "hi";

    LibraryDatabase db(":memory:");
    const ScanResult result = scanFolder(db, pathToUtf8(tmp.dir));
    EXPECT_EQ(result.added, 3);
    EXPECT_EQ(result.failed, 0);
    EXPECT_EQ(db.trackCount(), 3);

    const auto albums = db.albums();
    EXPECT_EQ(albums.size(), 2u);
    const auto found = db.search("hyperballad");
    ASSERT_EQ(found.tracks.size(), 1u);
    EXPECT_EQ(found.tracks[0].artist, "Björk");
    EXPECT_EQ(db.search("bjork").artists.size(), 1u);   // typed without the accent
    EXPECT_NEAR(found.tracks[0].durationSeconds, 1.0, 0.05);
    EXPECT_EQ(db.tracksOfAlbum("Ocean Eyes", "Lantier")[1].title, "Wave");
}

TEST(LibraryScannerTest, ARescanSkipsUnchangedFilesPicksUpChangesAndForgetsDeletedOnes) {
    TempDir tmp("lyric_scan_rescan");
    using lyric::testing::writeTaggedWav;
    const std::string keep = writeTaggedWav(tmp.dir / "keep.wav", {.title = "Keep", .artist = "A", .album = "X"});
    const std::string change = writeTaggedWav(tmp.dir / "change.wav", {.title = "Before", .artist = "A", .album = "X"});
    const std::string drop = writeTaggedWav(tmp.dir / "drop.wav", {.title = "Drop", .artist = "A", .album = "X"});

    LibraryDatabase db(":memory:");
    EXPECT_EQ(scanFolder(db, pathToUtf8(tmp.dir)).added, 3);
    db.recordPlay(keep);

    ScanResult again = scanFolder(db, pathToUtf8(tmp.dir));
    EXPECT_EQ(again.unchanged, 3);
    EXPECT_EQ(again.added + again.updated + again.removed, 0);

    // Edit one file (new tags, so a different size), delete another, add a new one.
    writeTaggedWav(tmp.dir / "change.wav", {.title = "After the edit", .artist = "A", .album = "X", .seconds = 2.0});
    fs::remove(pathFromUtf8(drop));
    writeTaggedWav(tmp.dir / "new.wav", {.title = "Fresh", .artist = "B", .album = "Y"});

    again = scanFolder(db, pathToUtf8(tmp.dir));
    EXPECT_EQ(again.updated, 1);
    EXPECT_EQ(again.added, 1);
    EXPECT_EQ(again.removed, 1);
    EXPECT_EQ(again.unchanged, 1);
    EXPECT_EQ(db.trackCount(), 3);
    EXPECT_EQ(db.track(change)->title, "After the edit");
    EXPECT_FALSE(db.track(drop));
    EXPECT_EQ(db.track(keep)->playCount, 1) << "re-scanning must not reset play counts";
}

TEST(LibraryScannerTest, ReportsProgressWithATotalKnownUpFront) {
    TempDir tmp("lyric_scan_progress");
    for (int i = 0; i < 5; ++i) {
        lyric::testing::writeTaggedWav(tmp.dir / ("t" + std::to_string(i) + ".wav"),
                                       {.title = "T" + std::to_string(i), .artist = "A", .album = "X"});
    }
    LibraryDatabase db(":memory:");
    int calls = 0;
    int lastSeen = 0;
    int total = 0;
    scanFolder(db, pathToUtf8(tmp.dir), [&](const ScanProgress& p) {
        ++calls;
        lastSeen = p.filesSeen;
        total = p.filesTotal;
    });
    EXPECT_EQ(calls, 5);
    EXPECT_EQ(lastSeen, 5);
    EXPECT_EQ(total, 5);
}

TEST(LibraryScannerTest, CancellingStopsEarlyAndDoesNotForgetAnything) {
    TempDir tmp("lyric_scan_cancel");
    const std::string a = lyric::testing::writeTaggedWav(tmp.dir / "a.wav", {.title = "A", .artist = "X", .album = "Y"});
    lyric::testing::writeTaggedWav(tmp.dir / "b.wav", {.title = "B", .artist = "X", .album = "Y"});
    LibraryDatabase db(":memory:");
    scanFolder(db, pathToUtf8(tmp.dir));
    ASSERT_EQ(db.trackCount(), 2);

    std::atomic<bool> cancel{true};
    const ScanResult result = scanFolder(db, pathToUtf8(tmp.dir), {}, &cancel);
    EXPECT_TRUE(result.cancelled);
    EXPECT_EQ(db.trackCount(), 2) << "a cancelled scan must not treat unseen files as deleted";
    EXPECT_TRUE(db.track(a));
}

TEST(LibraryScannerTest, UnreadableAudioFilesAreCountedNotFatal) {
    TempDir tmp("lyric_scan_failed");
    lyric::testing::writeTaggedWav(tmp.dir / "good.wav", {.title = "Good", .artist = "A", .album = "X"});
    std::ofstream(tmp.dir / "broken.mp3") << "this is not an mp3";
    LibraryDatabase db(":memory:");
    const ScanResult result = scanFolder(db, pathToUtf8(tmp.dir));
    EXPECT_EQ(result.added, 1);
    EXPECT_EQ(result.failed, 1);
    EXPECT_EQ(db.trackCount(), 1);
}

TEST(LibraryScannerTest, AMissingFolderIsAnEmptyScanNotACrash) {
    LibraryDatabase db(":memory:");
    const ScanResult result = scanFolder(db, "/definitely/not/here");
    EXPECT_EQ(result.added, 0);
    EXPECT_EQ(db.trackCount(), 0);
}

TEST(LibraryScannerTest, RecognisesAudioExtensionsCaseInsensitively) {
    EXPECT_TRUE(hasAudioExtension("a/b/Song.MP3"));
    EXPECT_TRUE(hasAudioExtension("x.flac"));
    EXPECT_TRUE(hasAudioExtension("x.M4A"));
    EXPECT_FALSE(hasAudioExtension("x.txt"));
    EXPECT_FALSE(hasAudioExtension("noextension"));
    EXPECT_FALSE(hasAudioExtension("cover.jpg"));
}
