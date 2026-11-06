// QueueFeeder: a song that is already in the list is never added again.

#include "Lyric/core/QueueFeeder.hpp"
#include <gtest/gtest.h>

#include <string>
#include <vector>

using lyric::core::ContextDeck;
using lyric::core::QueueFeeder;

using Strings = std::vector<std::string>;

TEST(QueueFeederDedupeTest, ASongAppendedTwiceOrAlreadyInTheListIsNotAddedAgain) {
    ContextDeck deck(":memory:", 1);
    QueueFeeder feeder(deck);
    feeder.setContext("online:session", Strings{"yt://a", "yt://b"}, 0, false);
    EXPECT_EQ(feeder.firstTrack(), "yt://a");
    feeder.appendPaths(Strings{"yt://b", "yt://c", "yt://c", "yt://a", "yt://d"});
    EXPECT_EQ(feeder.take(10, "yt://a"), (Strings{"yt://b", "yt://c", "yt://d"}));
}
