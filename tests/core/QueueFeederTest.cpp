// QueueFeeder: which tracks get queued next - in order, shuffled, repeating,
// and handing over to autoplay.

#include "Lyric/core/QueueFeeder.hpp"
#include <gtest/gtest.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

using lyric::core::ContextDeck;
using lyric::core::QueueFeeder;
using lyric::core::RepeatMode;

namespace {

std::vector<std::string> tracks(int n, const std::string& prefix = "t") {
    std::vector<std::string> out;
    for (int i = 0; i < n; ++i) {
        out.push_back(prefix + std::to_string(i));
    }
    return out;
}

using Strings = std::vector<std::string>;

} // namespace

TEST(QueueFeederTest, InOrderPlaysFromTheChosenTrackOnwards) {
    ContextDeck deck(":memory:", 1);
    QueueFeeder feeder(deck);
    feeder.setContext("album", tracks(6), 2, false);
    EXPECT_EQ(feeder.firstTrack(), "t2");
    EXPECT_EQ(feeder.take(10, "t2"), (Strings{"t3", "t4", "t5"}));
    EXPECT_TRUE(feeder.take(3, "t5").empty()) << "repeat is off, so the album simply ends";
}

TEST(QueueFeederTest, InOrderWithNoChosenTrackStartsAtTheFirst) {
    ContextDeck deck(":memory:", 1);
    QueueFeeder feeder(deck);
    feeder.setContext("album", tracks(3), -1, false);
    EXPECT_EQ(feeder.firstTrack(), "t0");
    EXPECT_EQ(feeder.take(2, "t0"), (Strings{"t1", "t2"}));
}

TEST(QueueFeederTest, TopUpGivesOnlyAsManyAsWanted) {
    ContextDeck deck(":memory:", 1);
    QueueFeeder feeder(deck);
    feeder.setContext("album", tracks(10), 0, false);
    feeder.firstTrack();
    EXPECT_EQ(feeder.take(3, "t0"), (Strings{"t1", "t2", "t3"}));
    EXPECT_EQ(feeder.take(0, "t0"), Strings{});
    EXPECT_EQ(feeder.take(2, "t0"), (Strings{"t4", "t5"}));
}

TEST(QueueFeederTest, RepeatAllWrapsAround) {
    ContextDeck deck(":memory:", 1);
    QueueFeeder feeder(deck);
    feeder.setRepeat(RepeatMode::All);
    feeder.setContext("album", tracks(3), 1, false);
    EXPECT_EQ(feeder.firstTrack(), "t1");
    EXPECT_EQ(feeder.take(5, "t1"), (Strings{"t2", "t0", "t1", "t2", "t0"}));
}

TEST(QueueFeederTest, RepeatOneQueuesTheCurrentTrackOnce) {
    ContextDeck deck(":memory:", 1);
    QueueFeeder feeder(deck);
    feeder.setContext("album", tracks(5), 0, false);
    feeder.firstTrack();
    feeder.setRepeat(RepeatMode::One);
    EXPECT_EQ(feeder.lookahead(6), 1u);
    EXPECT_EQ(feeder.take(1, "t0"), (Strings{"t0"}));
}

TEST(QueueFeederTest, ShuffledPlaysEveryTrackOnceBeforeAnyRepeat) {
    ContextDeck deck(":memory:", 5);
    QueueFeeder feeder(deck);
    feeder.setContext("lib", tracks(25), -1, true);
    Strings heard;
    heard.push_back(*feeder.firstTrack());
    for (const auto& t : feeder.take(100, heard.back())) {
        heard.push_back(t);
    }
    EXPECT_EQ(heard.size(), 25u);
    EXPECT_EQ(std::set<std::string>(heard.begin(), heard.end()).size(), 25u);
}

TEST(QueueFeederTest, ShuffledStartAtAChosenTrackNeverQueuesItAgainThisCycle) {
    ContextDeck deck(":memory:", 5);
    QueueFeeder feeder(deck);
    feeder.setContext("lib", tracks(12), 4, true);
    EXPECT_EQ(feeder.firstTrack(), "t4");
    const auto rest = feeder.take(100, "t4");
    EXPECT_EQ(rest.size(), 11u);
    EXPECT_EQ(std::count(rest.begin(), rest.end(), std::string("t4")), 0);
}

TEST(QueueFeederTest, ShuffledRepeatAllKeepsGoingWithoutRepeatingWithinACycle) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    feeder.setRepeat(RepeatMode::All);
    feeder.setContext("lib", tracks(5), -1, true);
    Strings heard;
    heard.push_back(*feeder.firstTrack());
    feeder.trackStarted(heard.back());
    while (heard.size() < 15) {
        const auto more = feeder.take(1, heard.back());
        ASSERT_EQ(more.size(), 1u);
        heard.push_back(more[0]);
        feeder.trackStarted(more[0]);
    }
    for (std::size_t cycle = 0; cycle < 3; ++cycle) {
        const std::set<std::string> unique(heard.begin() + static_cast<long>(cycle * 5), heard.begin() + static_cast<long>(cycle * 5 + 5));
        EXPECT_EQ(unique.size(), 5u) << "cycle " << cycle << " repeated a track";
    }
}

TEST(QueueFeederTest, ShuffledWithRepeatOffStopsWhenTheDeckIsFinished) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    feeder.setContext("lib", tracks(4), -1, true);
    feeder.firstTrack();
    EXPECT_EQ(feeder.take(10, "x").size(), 3u);
    EXPECT_TRUE(feeder.take(10, "x").empty());
}

TEST(QueueFeederTest, ShufflePersistsAcrossFeedersSharingADeck) {
    ContextDeck deck(":memory:", 8);
    Strings first;
    {
        QueueFeeder feeder(deck);
        feeder.setContext("lib", tracks(10), -1, true);
        first.push_back(*feeder.firstTrack());
        for (const auto& t : feeder.take(3, first.back())) {
            first.push_back(t);
        }
        for (const auto& t : first) {
            feeder.trackStarted(t);
        }
    }
    QueueFeeder again(deck);  // "after a restart": same deck, new feeder
    again.setContext("lib", tracks(10), -1, true);
    Strings second;
    second.push_back(*again.firstTrack());
    for (const auto& t : again.take(100, second.back())) {
        second.push_back(t);
    }
    EXPECT_EQ(second.size(), 6u);
    for (const auto& t : second) {
        EXPECT_EQ(std::count(first.begin(), first.end(), t), 0) << t << " repeated after the restart";
    }
}

TEST(QueueFeederTest, TracksQueuedButNeverHeardAreNotLostWhenTheContextChanges) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    feeder.setContext("lib", tracks(10), -1, true);
    feeder.firstTrack();
    feeder.take(4, "x");  // four drawn ahead, none heard
    feeder.setContext("other", tracks(3), 0, false);
    EXPECT_EQ(deck.unplayedCount("lib"), 9u) << "all but the track that was actually started";
    EXPECT_EQ(deck.pendingCount("lib"), 0u);
}

TEST(QueueFeederTest, TurningShuffleOnMidPlaylistCountsTheCurrentTrackAsHeard) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    feeder.setContext("pl", tracks(8), 0, false);
    feeder.firstTrack();
    feeder.setShuffle(true, "t0");
    const auto rest = feeder.take(100, "t0");
    EXPECT_EQ(rest.size(), 7u);
    EXPECT_EQ(std::count(rest.begin(), rest.end(), std::string("t0")), 0);
}

TEST(QueueFeederTest, ShuffleSwitchedOnBeforeThePlayerKnowsTheCurrentTrackStillExcludesIt) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    feeder.setContext("pl", tracks(8), 3, false);
    ASSERT_EQ(feeder.firstTrack(), "t3");
    feeder.setShuffle(true, "");  // current track not reported yet
    const auto rest = feeder.take(100, "");
    EXPECT_EQ(rest.size(), 7u);
    EXPECT_EQ(std::count(rest.begin(), rest.end(), std::string("t3")), 0);
}

TEST(QueueFeederTest, TurningShuffleOffContinuesInOrderAfterTheCurrentTrack) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    feeder.setContext("pl", tracks(8), -1, true);
    feeder.firstTrack();
    feeder.setShuffle(false, "t5");
    EXPECT_EQ(feeder.take(2, "t5"), (Strings{"t6", "t7"}));
}

TEST(QueueFeederTest, AutoplayContinuesWithAShuffledLibraryWhenTheContextEnds) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    feeder.setAutoplay(true, [] { return tracks(6, "lib"); });
    feeder.setContext("album", tracks(2), 0, false);
    feeder.firstTrack();
    const auto more = feeder.take(4, "t0");
    ASSERT_EQ(more.size(), 4u);
    EXPECT_EQ(more[0], "t1");
    EXPECT_EQ(more[1].substr(0, 3), "lib");
    EXPECT_TRUE(feeder.autoplayActive());
}

TEST(QueueFeederTest, AutoplayOffMeansTheQueueRunsDry) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    feeder.setAutoplay(false, [] { return tracks(6, "lib"); });
    feeder.setContext("album", tracks(2), 0, false);
    feeder.firstTrack();
    EXPECT_EQ(feeder.take(4, "t0"), (Strings{"t1"}));
}

TEST(QueueFeederTest, DroppedTracksCountAsHandled) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    feeder.setContext("lib", tracks(5), -1, true);
    feeder.firstTrack();
    const auto queued = feeder.take(2, "x");
    ASSERT_EQ(queued.size(), 2u);
    feeder.dropped(queued[0]);
    feeder.discardPending();
    EXPECT_EQ(deck.playedCount("lib"), 2u);
    EXPECT_EQ(deck.unplayedCount("lib"), 3u);
}

TEST(QueueFeederTest, ResetHistoryRestoresAFullDeck) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    feeder.setContext("lib", tracks(5), -1, true);
    feeder.firstTrack();
    feeder.take(3, "x");
    feeder.discardPending();
    feeder.resetHistory();
    EXPECT_EQ(deck.unplayedCount("lib"), 5u);
}

TEST(QueueFeederTest, AFinishedCycleStartsFreshWhenTheContextIsPlayedAgain) {
    ContextDeck deck(":memory:", 8);
    {
        QueueFeeder feeder(deck);
        feeder.setContext("lib", tracks(3), -1, true);
        feeder.trackStarted(*feeder.firstTrack());
        for (const auto& t : feeder.take(10, "x")) {
            feeder.trackStarted(t);
        }
    }
    QueueFeeder again(deck);
    again.setContext("lib", tracks(3), -1, true);
    EXPECT_TRUE(again.firstTrack().has_value());
    EXPECT_EQ(again.take(10, "x").size(), 2u);
}

TEST(QueueFeederTest, NewSongsFromARescanJoinTheRunningDeckWithoutTouchingTheHistory) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    feeder.setContext("library", tracks(6), -1, true);
    const std::string first = *feeder.firstTrack();
    feeder.trackStarted(first);
    auto grown = tracks(6);
    grown.push_back("new0");
    grown.push_back("new1");
    ASSERT_TRUE(feeder.refreshMembers("library", grown));
    EXPECT_EQ(deck.playedCount("library"), 1u);
    const auto rest = feeder.take(100, first);
    EXPECT_EQ(rest.size(), 7u);
    EXPECT_EQ(std::count(rest.begin(), rest.end(), std::string("new0")), 1);
    EXPECT_EQ(std::count(rest.begin(), rest.end(), first), 0);
}

TEST(QueueFeederTest, RemovedSongsLeaveTheDeckOnRefresh) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    feeder.setContext("pl", tracks(5), -1, true);
    feeder.firstTrack();
    ASSERT_TRUE(feeder.refreshMembers("pl", {"t0", "t1"}));
    EXPECT_LE(feeder.take(10, "x").size(), 2u);
}

TEST(QueueFeederTest, RefreshOfAnotherContextIsIgnored) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    feeder.setContext("album:x", tracks(3), 0, false);
    EXPECT_FALSE(feeder.refreshMembers("library", tracks(9)));
}

TEST(QueueFeederTest, InOrderContextsPickUpNewSongsAtTheEnd) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    feeder.setContext("pl", tracks(3), 0, false);
    feeder.firstTrack();
    ASSERT_TRUE(feeder.refreshMembers("pl", tracks(5)));
    EXPECT_EQ(feeder.take(10, "t0"), (Strings{"t1", "t2", "t3", "t4"}));
}

TEST(QueueFeederTest, InOrderContextKeepsItsPlaceWhenSongsBeforeTheCursorAreRemoved) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    feeder.setContext("album", tracks(6), 2, false);
    ASSERT_EQ(feeder.firstTrack(), "t2");
    EXPECT_EQ(feeder.take(2, "t2"), (Strings{"t3", "t4"}));
    ASSERT_TRUE(feeder.refreshMembers("album", {"t2", "t3", "t4", "t5"}));  // t0 and t1 were deleted
    EXPECT_EQ(feeder.take(3, "t2"), (Strings{"t5"})) << "the index moved, the place must not: t5 comes next, nothing is skipped";
}

TEST(QueueFeederTest, InOrderContextDoesNotRepeatAQueuedSongWhenOneIsInsertedBeforeTheCursor) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    feeder.setContext("album", tracks(5), 0, false);
    ASSERT_EQ(feeder.firstTrack(), "t0");
    EXPECT_EQ(feeder.take(2, "t0"), (Strings{"t1", "t2"}));
    ASSERT_TRUE(feeder.refreshMembers("album", {"t0", "new", "t1", "t2", "t3", "t4"}));
    EXPECT_EQ(feeder.take(5, "t0"), (Strings{"t3", "t4"})) << "t2 is already queued and must not play twice";
}

TEST(QueueFeederTest, NoContextMeansNothingToQueue) {
    ContextDeck deck(":memory:", 8);
    QueueFeeder feeder(deck);
    EXPECT_FALSE(feeder.firstTrack().has_value());
    EXPECT_TRUE(feeder.take(3, "x").empty());
}

// ---- Online contexts: streamed songs only ----------------------------------------

TEST(QueueFeederTest, AnOnlineContextNeverFallsBackToTheLocalLibrary) {
    ContextDeck deck(":memory:", 1);
    QueueFeeder feeder(deck);
    feeder.setAutoplay(true, [] { return Strings{"local1", "local2", "local3"}; });
    feeder.setContext("online:session", Strings{"yt://a", "yt://b"}, 0, false);
    ASSERT_TRUE(feeder.contextIsOnline());
    EXPECT_EQ(feeder.firstTrack(), "yt://a");
    EXPECT_EQ(feeder.take(5, "yt://a"), (Strings{"yt://b"}));
    EXPECT_TRUE(feeder.take(5, "yt://b").empty()) << "when the online songs run out it waits for more; it never plays local files";
    EXPECT_FALSE(feeder.autoplayActive());
}

TEST(QueueFeederTest, AnOnlineContextCanBeExtendedWhileItPlays) {
    ContextDeck deck(":memory:", 1);
    QueueFeeder feeder(deck);
    feeder.setContext("online:session", Strings{"yt://a"}, 0, false);
    EXPECT_EQ(feeder.firstTrack(), "yt://a");
    EXPECT_TRUE(feeder.take(3, "yt://a").empty());
    feeder.appendPaths(Strings{"yt://b", "yt://c"});
    EXPECT_EQ(feeder.take(3, "yt://a"), (Strings{"yt://b", "yt://c"}));
    EXPECT_EQ(feeder.lastPathOfContext(), "yt://c");
}

TEST(QueueFeederTest, ShuffleIsIgnoredForOnlineSongsAndLeavesNothingInTheDeck) {
    ContextDeck deck(":memory:", 1);
    QueueFeeder feeder(deck);
    feeder.setContext("online:session", Strings{"yt://a", "yt://b", "yt://c"}, 0, true);
    EXPECT_FALSE(feeder.shuffle()) << "streamed songs are played in order";
    EXPECT_EQ(feeder.firstTrack(), "yt://a");
    feeder.setShuffle(true, "yt://a");
    EXPECT_FALSE(feeder.shuffle());
    EXPECT_EQ(feeder.take(5, "yt://a"), (Strings{"yt://b", "yt://c"}));
    EXPECT_EQ(deck.unplayedCount("online:session"), 0u) << "nothing about streamed songs is remembered by the shuffle history";
}

TEST(QueueFeederTest, AppendingToALocalContextIsIgnored) {
    ContextDeck deck(":memory:", 1);
    QueueFeeder feeder(deck);
    feeder.setContext("album", tracks(2), 0, false);
    feeder.appendPaths(Strings{"x"});
    EXPECT_EQ(feeder.lastPathOfContext(), "x") << "in-order contexts may be extended";
    feeder.setContext("album2", tracks(2), 0, true);
    feeder.appendPaths(Strings{"y"});
    EXPECT_NE(feeder.lastPathOfContext(), "y") << "a shuffled deck is not extended this way";
}
