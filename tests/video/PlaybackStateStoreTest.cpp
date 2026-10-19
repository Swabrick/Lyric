#include "Lyric/video/PlaybackStateStore.hpp"
#include <gtest/gtest.h>

#include <filesystem>
#include <sqlite3.h>

using lyric::video::PlaybackState;
using lyric::video::PlaybackStateStore;

TEST(PlaybackStateStoreTest, OpensInMemoryDatabase) {
    PlaybackStateStore store;
    EXPECT_TRUE(store.open(":memory:"));
}

TEST(PlaybackStateStoreTest, LoadReturnsNulloptForUnknownFile) {
    PlaybackStateStore store;
    ASSERT_TRUE(store.open(":memory:"));
    EXPECT_FALSE(store.load("C:\\never\\saved.mkv").has_value());
}

TEST(PlaybackStateStoreTest, SaveThenLoadRoundTrips) {
    PlaybackStateStore store;
    ASSERT_TRUE(store.open(":memory:"));

    PlaybackState state;
    state.path = "C:\\Videos\\show.mkv";
    state.positionSeconds = 842.5;
    state.audioTrackId = 2;
    state.subtitleTrackId = 1;
    state.subtitleDelaySeconds = -0.25;

    ASSERT_TRUE(store.save(state));

    auto loaded = store.load(state.path);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_EQ(loaded->path, state.path);
    EXPECT_DOUBLE_EQ(loaded->positionSeconds, state.positionSeconds);
    EXPECT_EQ(loaded->audioTrackId, state.audioTrackId);
    EXPECT_EQ(loaded->subtitleTrackId, state.subtitleTrackId);
    EXPECT_DOUBLE_EQ(loaded->subtitleDelaySeconds, state.subtitleDelaySeconds);
}

TEST(PlaybackStateStoreTest, SavingAgainUpdatesRatherThanDuplicates) {
    PlaybackStateStore store;
    ASSERT_TRUE(store.open(":memory:"));

    PlaybackState state;
    state.path = "C:\\Videos\\show.mkv";
    state.positionSeconds = 10.0;
    store.save(state);

    state.positionSeconds = 500.0;
    store.save(state);

    auto loaded = store.load(state.path);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_DOUBLE_EQ(loaded->positionSeconds, 500.0);
}

TEST(PlaybackStateStoreTest, DifferentFilesHaveIndependentState) {
    PlaybackStateStore store;
    ASSERT_TRUE(store.open(":memory:"));

    PlaybackState a;
    a.path = "a.mkv";
    a.positionSeconds = 100.0;

    PlaybackState b;
    b.path = "b.mkv";
    b.positionSeconds = 200.0;

    store.save(a);
    store.save(b);

    EXPECT_DOUBLE_EQ(store.load("a.mkv")->positionSeconds, 100.0);
    EXPECT_DOUBLE_EQ(store.load("b.mkv")->positionSeconds, 200.0);
}

TEST(PlaybackStateStoreTest, PersistsAcrossReopenWhenUsingARealFile) {
    // Proves state actually survives closing and reopening the database -
    // the whole point of crash-recovery resume is surviving a restart,
    // not just staying correct within one run.
    const std::string path = (std::filesystem::temp_directory_path() / "lyric_test_playback_state.sqlite3").string();
    std::filesystem::remove(path);

    {
        PlaybackStateStore store;
        ASSERT_TRUE(store.open(path));
        PlaybackState state;
        state.path = "resume_test.mkv";
        state.positionSeconds = 321.0;
        ASSERT_TRUE(store.save(state));
    }

    {
        PlaybackStateStore store;
        ASSERT_TRUE(store.open(path));
        auto loaded = store.load("resume_test.mkv");
        ASSERT_TRUE(loaded.has_value());
        EXPECT_DOUBLE_EQ(loaded->positionSeconds, 321.0);
    }

    std::filesystem::remove(path);
    std::filesystem::remove(path + "-wal");
    std::filesystem::remove(path + "-shm");
}

TEST(PlaybackStateStoreTest, RecentListsTheNewestSavesFirstAndKeepsTheDuration) {
    PlaybackStateStore store;
    ASSERT_TRUE(store.open(":memory:"));
    for (const char* name : {"a.mkv", "b.mkv", "c.mkv"}) {
        PlaybackState s;
        s.path = name;
        s.positionSeconds = 100;
        s.durationSeconds = 1400;
        store.save(s);
    }
    PlaybackState again;
    again.path = "a.mkv";
    again.positionSeconds = 250;
    again.durationSeconds = 1400;
    store.save(again);  // a.mkv becomes the most recent

    const auto recent = store.recent(2);
    ASSERT_EQ(recent.size(), 2u);
    EXPECT_EQ(recent[0].path, "a.mkv");
    EXPECT_DOUBLE_EQ(recent[0].positionSeconds, 250);
    EXPECT_DOUBLE_EQ(recent[0].durationSeconds, 1400);
    EXPECT_EQ(recent[1].path, "c.mkv");
    EXPECT_EQ(store.recent(10).size(), 3u);
}

TEST(PlaybackStateStoreTest, EraseForgetsAFile) {
    PlaybackStateStore store;
    ASSERT_TRUE(store.open(":memory:"));
    PlaybackState s;
    s.path = "a.mkv";
    s.positionSeconds = 100;
    store.save(s);
    EXPECT_TRUE(store.erase("a.mkv"));
    EXPECT_FALSE(store.load("a.mkv").has_value());
    EXPECT_TRUE(store.recent(5).empty());
}

TEST(PlaybackStateStoreTest, AnOldDatabaseWithoutTheNewColumnsIsUpgraded) {
    const auto path = (std::filesystem::temp_directory_path() / "lyric_old_state.sqlite3").string();
    std::filesystem::remove(path);
    {
        sqlite3* db = nullptr;
        ASSERT_EQ(sqlite3_open(path.c_str(), &db), SQLITE_OK);
        sqlite3_exec(db,
                     "CREATE TABLE playback_state (path TEXT PRIMARY KEY, position_seconds REAL NOT NULL,"
                     " audio_track_id INTEGER NOT NULL DEFAULT -1, subtitle_track_id INTEGER NOT NULL DEFAULT -1,"
                     " subtitle_delay_seconds REAL NOT NULL DEFAULT 0, updated_at INTEGER NOT NULL DEFAULT 0);"
                     "INSERT INTO playback_state(path, position_seconds) VALUES('old.mkv', 321.0);",
                     nullptr, nullptr, nullptr);
        sqlite3_close(db);
    }
    PlaybackStateStore store;
    ASSERT_TRUE(store.open(path));
    const auto old = store.load("old.mkv");
    ASSERT_TRUE(old.has_value());
    EXPECT_DOUBLE_EQ(old->positionSeconds, 321.0);
    EXPECT_DOUBLE_EQ(old->durationSeconds, 0.0);
    PlaybackState s;
    s.path = "new.mkv";
    s.positionSeconds = 5;
    s.durationSeconds = 60;
    EXPECT_TRUE(store.save(s));
    EXPECT_EQ(store.recent(5).front().path, "new.mkv");
}
