// QueueFeeder::rewindInOrder: after the engine's queue is thrown away, an in-order walk continues
// after the audible song instead of skipping the songs that had been handed out but never heard.

#include "Lyric/core/QueueFeeder.hpp"
#include <gtest/gtest.h>

#include <string>
#include <vector>

using lyric::core::ContextDeck;
using lyric::core::QueueFeeder;
using lyric::core::RepeatMode;

using Strings = std::vector<std::string>;

namespace {
Strings library(int n) {
    Strings out;
    for (int i = 0; i < n; ++i) out.push_back("/m/s" + std::to_string(i) + ".mp3");
    return out;
}
}  // namespace

TEST(QueueFeederRewindTest, WithoutARewindTheDiscardedSongsAreLost) {
    ContextDeck deck(":memory:", 1);
    QueueFeeder feeder(deck);
    const auto lib = library(10);
    feeder.setContext("c", lib, 2, false);
    ASSERT_EQ(*feeder.firstTrack(), lib[2]);
    EXPECT_EQ(feeder.take(16, lib[2]).size(), 7u);  // s3..s9 handed out, then thrown away by the caller
    EXPECT_TRUE(feeder.take(1, lib[2]).empty());    // nothing left: this is the bug the rewind fixes
}

TEST(QueueFeederRewindTest, ContinuesAfterTheAnchor) {
    ContextDeck deck(":memory:", 1);
    QueueFeeder feeder(deck);
    const auto lib = library(10);
    feeder.setContext("c", lib, 2, false);
    feeder.firstTrack();
    feeder.take(16, lib[2]);
    feeder.rewindInOrder(lib[2]);
    EXPECT_EQ(feeder.take(3, lib[2]), (Strings{lib[3], lib[4], lib[5]}));
}

TEST(QueueFeederRewindTest, AnchorAheadOfTheSpeakersKeepsThoseSongsQueuedOnce) {
    ContextDeck deck(":memory:", 1);
    QueueFeeder feeder(deck);
    const auto lib = library(10);
    feeder.setContext("c", lib, 0, false);
    feeder.firstTrack();
    feeder.take(8, lib[0]);
    feeder.rewindInOrder(lib[2]);  // s1 and s2 stay mixed in ahead: the walk resumes after s2
    EXPECT_EQ(feeder.take(2, lib[0]), (Strings{lib[3], lib[4]}));
}

TEST(QueueFeederRewindTest, RepeatAllStillWrapsFromTheRewoundPosition) {
    ContextDeck deck(":memory:", 1);
    QueueFeeder feeder(deck);
    const auto lib = library(4);
    feeder.setRepeat(RepeatMode::All);
    feeder.setContext("c", lib, 2, false);
    feeder.firstTrack();
    feeder.take(16, lib[2]);
    feeder.rewindInOrder(lib[2]);
    EXPECT_EQ(feeder.take(4, lib[2]), (Strings{lib[3], lib[0], lib[1], lib[2]}));
}

TEST(QueueFeederRewindTest, NoEffectWhileShuffledOrWithAnUnknownAnchor) {
    ContextDeck deck(":memory:", 1);
    QueueFeeder feeder(deck);
    const auto lib = library(6);
    feeder.setContext("c", lib, 1, false);
    feeder.firstTrack();
    feeder.rewindInOrder("/m/nope.mp3");
    EXPECT_EQ(feeder.take(1, lib[1]), (Strings{lib[2]}));  // unchanged
    feeder.setShuffle(true, lib[1]);
    feeder.rewindInOrder(lib[0]);  // ignored while shuffled
    EXPECT_TRUE(feeder.shuffle());
}
