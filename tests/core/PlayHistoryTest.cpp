#include "Lyric/core/PlayHistory.hpp"

#include <gtest/gtest.h>

using lyric::core::PlayHistory;
using Paths = std::vector<std::string>;

TEST(PlayHistoryTest, StartsEmptyAndPreviousFindsNothing) {
    PlayHistory history;
    EXPECT_TRUE(history.empty());
    EXPECT_FALSE(history.popLast());
    EXPECT_TRUE(history.rewindTo(0).empty());
}

TEST(PlayHistoryTest, PreviousWalksBackThroughEverySongThatPlayed) {
    PlayHistory history;
    for (const char* p : {"a", "b", "c", "d"}) history.push(p);
    EXPECT_EQ(history.popLast(), "d");
    EXPECT_EQ(history.popLast(), "c");
    EXPECT_EQ(history.popLast(), "b");
    EXPECT_EQ(history.popLast(), "a");
    EXPECT_FALSE(history.popLast());
}

TEST(PlayHistoryTest, SongsSkippedOverCountAsPlayedInOrder) {
    PlayHistory history;
    history.push("a");
    history.pushAll({"b", "c"});
    EXPECT_EQ(history.entries(), (Paths{"a", "b", "c"}));
}

TEST(PlayHistoryTest, GoingBackToAnEntryReturnsItAndEverythingAfterItInOrder) {
    PlayHistory history;
    history.pushAll({"a", "b", "c", "d"});
    EXPECT_EQ(history.rewindTo(1), (Paths{"b", "c", "d"}));
    EXPECT_EQ(history.entries(), (Paths{"a"}));
    EXPECT_TRUE(history.rewindTo(5).empty());
    EXPECT_EQ(history.entries(), (Paths{"a"})) << "an index past the end changes nothing";
}

TEST(PlayHistoryTest, TheOldestEntriesFallOffAtTheLimit) {
    PlayHistory history(3);
    history.pushAll({"a", "b", "c", "d", "e"});
    EXPECT_EQ(history.entries(), (Paths{"c", "d", "e"}));
    history.push("f");
    EXPECT_EQ(history.entries(), (Paths{"d", "e", "f"}));
}

TEST(PlayHistoryTest, TheSameSongCanBeInTwice) {
    PlayHistory history;
    history.push("a");
    history.push("a");
    EXPECT_EQ(history.size(), 2u);
    history.push("");
    EXPECT_EQ(history.size(), 2u) << "an empty path is never a song";
}
