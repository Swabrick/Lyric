// Editing the waiting part of the queue (the "Up Next" list's remove / reorder).
// The engine is never started: only the queue bookkeeping is under test.

#include "Lyric/core/AudioEngine.hpp"
#include <gtest/gtest.h>

#include <string>
#include <vector>

using lyric::core::AudioEngine;
using Strings = std::vector<std::string>;


TEST(AudioEngineQueueEditTest, RemoveTakesOutOneTrack) {
    AudioEngine engine;
    for (const char* p : {"a", "b", "c", "d"}) engine.enqueue(p);
    EXPECT_TRUE(engine.removeQueued(1));
    EXPECT_EQ(engine.queuedPaths(), (Strings{"a", "c", "d"}));
}

TEST(AudioEngineQueueEditTest, RemoveOutOfRangeIsRefused) {
    AudioEngine engine;
    engine.enqueue("a");
    EXPECT_FALSE(engine.removeQueued(1));
    EXPECT_EQ(engine.queuedPaths(), Strings{"a"});
}

TEST(AudioEngineQueueEditTest, MoveForwardAndBackward) {
    AudioEngine engine;
    for (const char* p : {"a", "b", "c", "d"}) engine.enqueue(p);
    EXPECT_TRUE(engine.moveQueued(0, 2));
    EXPECT_EQ(engine.queuedPaths(), (Strings{"b", "c", "a", "d"}));
    EXPECT_TRUE(engine.moveQueued(3, 0));
    EXPECT_EQ(engine.queuedPaths(), (Strings{"d", "b", "c", "a"}));
}

TEST(AudioEngineQueueEditTest, MoveToTheSamePlaceChangesNothing) {
    AudioEngine engine;
    for (const char* p : {"a", "b"}) engine.enqueue(p);
    EXPECT_TRUE(engine.moveQueued(1, 1));
    EXPECT_EQ(engine.queuedPaths(), (Strings{"a", "b"}));
}

TEST(AudioEngineQueueEditTest, MoveOutOfRangeIsRefused) {
    AudioEngine engine;
    for (const char* p : {"a", "b"}) engine.enqueue(p);
    EXPECT_FALSE(engine.moveQueued(0, 2));
    EXPECT_FALSE(engine.moveQueued(5, 0));
    EXPECT_EQ(engine.queuedPaths(), (Strings{"a", "b"}));
}

TEST(AudioEngineQueueEditTest, InsertPutsATrackWhereAsked) {
    AudioEngine engine;
    for (const char* p : {"a", "b"}) engine.enqueue(p);
    engine.insertQueued(0, "x");
    engine.insertQueued(2, "y");
    engine.insertQueued(99, "z");  // past the end: appended
    EXPECT_EQ(engine.queuedPaths(), (Strings{"x", "a", "y", "b", "z"}));
}
