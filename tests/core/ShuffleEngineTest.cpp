#include "Lyric/core/ShuffleEngine.hpp"
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <set>

using lyric::core::ShuffleEngine;

namespace {

std::string makeTempDir() {
    auto dir = std::filesystem::temp_directory_path() / "lyric_shuffle_engine_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    return dir.string();
}

void writeFile(const std::string& dir, const std::string& name, const std::string& content) {
    std::ofstream file(dir + "/" + name, std::ios::binary);
    file << content;
}

} // namespace

TEST(ShuffleEngineTest, ScanningEmptyCatalogBuildsFullUnplayedDeck) {
    const std::string dir = makeTempDir();
    writeFile(dir, "a.mp3", "content a");
    writeFile(dir, "b.mp3", "content b");
    writeFile(dir, "c.mp3", "content c");
    writeFile(dir, "notes.txt", "not audio - should be ignored");

    ShuffleEngine engine;
    ASSERT_TRUE(engine.open(":memory:"));

    int newCount = engine.scanFolder(dir);

    EXPECT_EQ(newCount, 3);
    EXPECT_EQ(engine.unplayedCount(), 3u);
    EXPECT_EQ(engine.playedCount(), 0u);

    std::filesystem::remove_all(dir);
}

TEST(ShuffleEngineTest, NextCyclesThroughEveryTrackBeforeRepeatingAny) {
    const std::string dir = makeTempDir();
    writeFile(dir, "a.mp3", "content a");
    writeFile(dir, "b.mp3", "content b");
    writeFile(dir, "c.mp3", "content c");

    ShuffleEngine engine;
    ASSERT_TRUE(engine.open(":memory:"));
    engine.scanFolder(dir);

    std::set<std::string> seenInFirstCycle;
    for (int i = 0; i < 3; ++i) {
        auto path = engine.next();
        ASSERT_TRUE(path.has_value());
        // The core non-repeat invariant: nothing seen twice within one
        // full cycle through the library.
        EXPECT_TRUE(seenInFirstCycle.insert(*path).second)
            << "Track repeated before the full deck was exhausted: " << *path;
    }

    EXPECT_EQ(engine.unplayedCount(), 0u);
    EXPECT_EQ(engine.playedCount(), 3u);

    std::filesystem::remove_all(dir);
}

TEST(ShuffleEngineTest, NextReshufflesForANewCycleOnceDeckIsExhausted) {
    const std::string dir = makeTempDir();
    writeFile(dir, "a.mp3", "content a");
    writeFile(dir, "b.mp3", "content b");

    ShuffleEngine engine;
    ASSERT_TRUE(engine.open(":memory:"));
    engine.scanFolder(dir);

    engine.next();
    engine.next(); // first cycle exhausted

    auto thirdPlay = engine.next(); // should trigger an automatic reshuffle
    EXPECT_TRUE(thirdPlay.has_value());
    EXPECT_EQ(engine.unplayedCount(), 1u); // one left after this pick
    EXPECT_EQ(engine.playedCount(), 1u);

    std::filesystem::remove_all(dir);
}

TEST(ShuffleEngineTest, ResetHistoryClearsPlayedAndRebuildsUnplayed) {
    const std::string dir = makeTempDir();
    writeFile(dir, "a.mp3", "content a");
    writeFile(dir, "b.mp3", "content b");

    ShuffleEngine engine;
    ASSERT_TRUE(engine.open(":memory:"));
    engine.scanFolder(dir);

    engine.next(); // move one track into "played"
    EXPECT_EQ(engine.playedCount(), 1u);

    engine.resetHistory();

    EXPECT_EQ(engine.playedCount(), 0u);
    EXPECT_EQ(engine.unplayedCount(), 2u);

    std::filesystem::remove_all(dir);
}

TEST(ShuffleEngineTest, RescanningWithNewFilesOnlyGrowsUnplayedDeck) {
    const std::string dir = makeTempDir();
    writeFile(dir, "a.mp3", "content a");
    writeFile(dir, "b.mp3", "content b");

    ShuffleEngine engine;
    ASSERT_TRUE(engine.open(":memory:"));
    engine.scanFolder(dir);

    engine.next(); // "a" or "b" moves into played
    EXPECT_EQ(engine.playedCount(), 1u);
    EXPECT_EQ(engine.unplayedCount(), 1u);

    writeFile(dir, "c.mp3", "content c"); // simulate a new file appearing
    int newCount = engine.scanFolder(dir);

    EXPECT_EQ(newCount, 1);
    EXPECT_EQ(engine.unplayedCount(), 2u); // grew
    EXPECT_EQ(engine.playedCount(), 1u);   // untouched - per the handout's requirement

    std::filesystem::remove_all(dir);
}

TEST(ShuffleEngineTest, NextReturnsNulloptWhenCatalogIsEmpty) {
    ShuffleEngine engine;
    ASSERT_TRUE(engine.open(":memory:"));

    EXPECT_FALSE(engine.next().has_value());
}
