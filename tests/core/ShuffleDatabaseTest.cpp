#include "Lyric/core/ShuffleDatabase.hpp"
#include <gtest/gtest.h>

#include <filesystem>
#include <vector>

using lyric::core::ShuffleDatabase;
using lyric::core::TrackRecord;

TEST(ShuffleDatabaseTest, OpensInMemoryDatabase) {
    ShuffleDatabase db;
    EXPECT_TRUE(db.open(":memory:"));
}

TEST(ShuffleDatabaseTest, UpsertTrackReturnsValidId) {
    ShuffleDatabase db;
    ASSERT_TRUE(db.open(":memory:"));

    auto id = db.upsertTrack("C:\\Music\\song.mp3", "abc123", 42, 1000);
    EXPECT_GT(id, 0);
}

TEST(ShuffleDatabaseTest, UpsertingSameHashAndSizeUpdatesRatherThanDuplicates) {
    ShuffleDatabase db;
    ASSERT_TRUE(db.open(":memory:"));

    auto firstId = db.upsertTrack("C:\\Music\\song.mp3", "abc123", 42, 1000);
    auto secondId = db.upsertTrack("D:\\Moved\\song.mp3", "abc123", 42, 1000); // same content, moved

    EXPECT_EQ(firstId, secondId);
    EXPECT_EQ(db.allTracks().size(), 1u);

    auto found = db.findTrackByHash("abc123", 1000);
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->path, "D:\\Moved\\song.mp3"); // path should reflect the latest scan
}

TEST(ShuffleDatabaseTest, FindTrackByHashReturnsNulloptWhenNotFound) {
    ShuffleDatabase db;
    ASSERT_TRUE(db.open(":memory:"));

    EXPECT_FALSE(db.findTrackByHash("doesnotexist", 123).has_value());
}

TEST(ShuffleDatabaseTest, AllTracksReturnsEveryInsertedTrack) {
    ShuffleDatabase db;
    ASSERT_TRUE(db.open(":memory:"));

    db.upsertTrack("a.mp3", "hashA", 1, 100);
    db.upsertTrack("b.mp3", "hashB", 2, 200);
    db.upsertTrack("c.mp3", "hashC", 3, 300);

    EXPECT_EQ(db.allTracks().size(), 3u);
}

TEST(ShuffleDatabaseTest, DeckRoundTripsThroughSaveAndLoad) {
    ShuffleDatabase db;
    ASSERT_TRUE(db.open(":memory:"));

    auto id1 = db.upsertTrack("a.mp3", "hashA", 1, 100);
    auto id2 = db.upsertTrack("b.mp3", "hashB", 2, 200);
    auto id3 = db.upsertTrack("c.mp3", "hashC", 3, 300);

    std::vector<std::int64_t> unplayed = {id3, id1, id2}; // deliberately shuffled order
    ASSERT_TRUE(db.saveUnplayedDeck(unplayed));

    EXPECT_EQ(db.loadUnplayedDeck(), unplayed); // order must be preserved exactly
}

TEST(ShuffleDatabaseTest, SavingDeckAgainReplacesThePreviousOne) {
    ShuffleDatabase db;
    ASSERT_TRUE(db.open(":memory:"));

    auto id1 = db.upsertTrack("a.mp3", "hashA", 1, 100);
    auto id2 = db.upsertTrack("b.mp3", "hashB", 2, 200);

    ASSERT_TRUE(db.saveUnplayedDeck({id1, id2}));
    ASSERT_TRUE(db.saveUnplayedDeck({id2})); // shorter - id1 should be gone, not just appended-over

    EXPECT_EQ(db.loadUnplayedDeck(), std::vector<std::int64_t>{id2});
}

TEST(ShuffleDatabaseTest, PlayedAndUnplayedDecksAreIndependent) {
    ShuffleDatabase db;
    ASSERT_TRUE(db.open(":memory:"));

    auto id1 = db.upsertTrack("a.mp3", "hashA", 1, 100);
    auto id2 = db.upsertTrack("b.mp3", "hashB", 2, 200);

    ASSERT_TRUE(db.saveUnplayedDeck({id1}));
    ASSERT_TRUE(db.savePlayedDeck({id2}));

    EXPECT_EQ(db.loadUnplayedDeck(), std::vector<std::int64_t>{id1});
    EXPECT_EQ(db.loadPlayedDeck(), std::vector<std::int64_t>{id2});
}

TEST(ShuffleDatabaseTest, PersistsAcrossReopenWhenUsingARealFile) {
    // Uses a real temp file (not :memory:) to prove state actually
    // survives closing and reopening the database - the entire point of
    // a "100-Year Memory Deck" is surviving app restarts, crashes, or
    // reboots, not just staying correct within one run.
    const std::string path = (std::filesystem::temp_directory_path() / "lyric_test_shuffle_db.sqlite3").string();
    std::filesystem::remove(path); // start clean in case a previous run left it behind

    std::int64_t trackId = 0;
    {
        ShuffleDatabase db;
        ASSERT_TRUE(db.open(path));
        trackId = db.upsertTrack("a.mp3", "hashA", 1, 100);
        ASSERT_TRUE(db.saveUnplayedDeck({trackId}));
    } // db closes here (destructor)

    {
        ShuffleDatabase db;
        ASSERT_TRUE(db.open(path));
        EXPECT_EQ(db.loadUnplayedDeck(), std::vector<std::int64_t>{trackId});
    }

    std::filesystem::remove(path);
    std::filesystem::remove(path + "-wal");
    std::filesystem::remove(path + "-shm");
}
