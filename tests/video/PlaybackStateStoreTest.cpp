#include "Lyric/video/PlaybackStateStore.hpp"
#include <gtest/gtest.h>

#include <filesystem>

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
