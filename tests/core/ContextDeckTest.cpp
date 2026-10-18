// The persistent per-context shuffle deck: the non-repeat invariant, restarts,
// mid-deck insertion, pending (drawn but unheard) tracks and cycle changes.

#include "Lyric/core/ContextDeck.hpp"
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

using lyric::core::ContextDeck;

namespace {

std::vector<std::string> tracks(int n, const std::string& prefix = "t") {
    std::vector<std::string> out;
    for (int i = 0; i < n; ++i) {
        out.push_back(prefix + std::to_string(i));
    }
    return out;
}

std::string tempDb(const std::string& name) {
    const auto path = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove(path);
    std::filesystem::remove(path.string() + "-wal");
    std::filesystem::remove(path.string() + "-shm");
    return path.string();
}

/// Draws and confirms `count` tracks.
std::vector<std::string> play(ContextDeck& deck, const std::string& ctx, int count, bool reshuffle = false) {
    std::vector<std::string> heard;
    for (int i = 0; i < count; ++i) {
        const auto next = deck.draw(ctx, reshuffle);
        if (!next) {
            break;
        }
        deck.confirm(ctx, *next);
        heard.push_back(*next);
    }
    return heard;
}

} // namespace

TEST(ContextDeckTest, NewContextHoldsEveryMemberOnceAndNothingIsPlayed) {
    ContextDeck deck(":memory:", 1);
    EXPECT_EQ(deck.sync("album", tracks(10)), 10u);
    EXPECT_EQ(deck.unplayedCount("album"), 10u);
    EXPECT_EQ(deck.playedCount("album"), 0u);
    EXPECT_EQ(deck.pendingCount("album"), 0u);
}

TEST(ContextDeckTest, DuplicateMembersCountOnce) {
    ContextDeck deck(":memory:", 1);
    deck.sync("c", {"a", "b", "a", "b", "c"});
    EXPECT_EQ(deck.unplayedCount("c"), 3u);
}

TEST(ContextDeckTest, EveryTrackPlaysExactlyOnceBeforeAnyRepeat) {
    ContextDeck deck(":memory:", 7);
    deck.sync("lib", tracks(50));
    const auto heard = play(deck, "lib", 50);
    ASSERT_EQ(heard.size(), 50u);
    EXPECT_EQ(std::set<std::string>(heard.begin(), heard.end()).size(), 50u);
    EXPECT_FALSE(deck.draw("lib", false).has_value());  // exhausted, and no reshuffle allowed
}

TEST(ContextDeckTest, TheOrderIsShuffledNotTheLibraryOrder) {
    ContextDeck deck(":memory:", 3);
    deck.sync("lib", tracks(40));
    const auto heard = play(deck, "lib", 40);
    EXPECT_NE(heard, tracks(40));
}

TEST(ContextDeckTest, DifferentSeedsGiveDifferentOrders) {
    ContextDeck a(":memory:", 1);
    ContextDeck b(":memory:", 2);
    a.sync("lib", tracks(30));
    b.sync("lib", tracks(30));
    EXPECT_NE(a.unplayed("lib"), b.unplayed("lib"));
}

TEST(ContextDeckTest, ReshufflingStartsANewCycleWhereEverythingPlaysAgainOnce) {
    ContextDeck deck(":memory:", 5);
    deck.sync("lib", tracks(8));
    const auto first = play(deck, "lib", 8);
    const auto second = play(deck, "lib", 8, /*reshuffle=*/true);
    ASSERT_EQ(second.size(), 8u);
    EXPECT_EQ(std::set<std::string>(second.begin(), second.end()).size(), 8u);
    EXPECT_NE(second.front(), first.back()) << "the track heard last must not open the next cycle";
}

TEST(ContextDeckTest, ASingleTrackContextRepeatsItself) {
    ContextDeck deck(":memory:", 5);
    deck.sync("one", {"only"});
    EXPECT_EQ(play(deck, "one", 3, true), (std::vector<std::string>{"only", "only", "only"}));
}

TEST(ContextDeckTest, PendingTracksAreNotHeardUntilConfirmed) {
    ContextDeck deck(":memory:", 5);
    deck.sync("lib", tracks(6));
    const auto a = deck.draw("lib", false);
    const auto b = deck.draw("lib", false);
    ASSERT_TRUE(a && b);
    EXPECT_EQ(deck.pendingCount("lib"), 2u);
    EXPECT_EQ(deck.unplayedCount("lib"), 4u);
    EXPECT_EQ(deck.playedCount("lib"), 0u);
    deck.confirm("lib", *a);
    EXPECT_EQ(deck.pendingCount("lib"), 1u);
    EXPECT_EQ(deck.playedCount("lib"), 1u);
}

TEST(ContextDeckTest, RollbackReturnsPendingTracksToTheFrontInTheirOldOrder) {
    ContextDeck deck(":memory:", 11);
    deck.sync("lib", tracks(10));
    const auto before = deck.unplayed("lib");
    const auto a = deck.draw("lib", false);
    const auto b = deck.draw("lib", false);
    const auto c = deck.draw("lib", false);
    ASSERT_TRUE(a && b && c);
    deck.rollbackPending("lib");
    EXPECT_EQ(deck.pendingCount("lib"), 0u);
    EXPECT_EQ(deck.unplayed("lib"), before) << "rollback must restore exactly the deck the user would have seen";
}

TEST(ContextDeckTest, ANewCycleIsNeverStartedWhileTracksAreStillPending) {
    ContextDeck deck(":memory:", 5);
    deck.sync("lib", tracks(3));
    const auto a = deck.draw("lib", true);
    const auto b = deck.draw("lib", true);
    const auto c = deck.draw("lib", true);
    ASSERT_TRUE(a && b && c);
    EXPECT_FALSE(deck.draw("lib", true).has_value());  // all three are queued, none heard yet
    deck.confirm("lib", *a);
    deck.confirm("lib", *b);
    EXPECT_FALSE(deck.draw("lib", true).has_value());  // c still pending
    deck.confirm("lib", *c);
    EXPECT_TRUE(deck.draw("lib", true).has_value());
}

TEST(ContextDeckTest, ProgressSurvivesARestart) {
    const std::string db = tempDb("lyric_ctxdeck_restart.sqlite3");
    std::vector<std::string> heardBefore;
    {
        ContextDeck deck(db, 9);
        deck.sync("lib", tracks(20));
        heardBefore = play(deck, "lib", 7);
    }
    ContextDeck again(db, 99);  // a different seed: the order must come from the file
    again.sync("lib", tracks(20));
    EXPECT_EQ(again.playedCount("lib"), 7u);
    EXPECT_EQ(again.unplayedCount("lib"), 13u);
    const auto rest = play(again, "lib", 13);
    std::set<std::string> everything(heardBefore.begin(), heardBefore.end());
    everything.insert(rest.begin(), rest.end());
    EXPECT_EQ(everything.size(), 20u) << "no track may repeat across the restart";
    EXPECT_EQ(heardBefore.size() + rest.size(), 20u);
}

TEST(ContextDeckTest, AfterACrashPendingTracksAreRestoredNotLost) {
    const std::string db = tempDb("lyric_ctxdeck_crash.sqlite3");
    {
        ContextDeck deck(db, 9);
        deck.sync("lib", tracks(10));
        play(deck, "lib", 2);
        deck.draw("lib", false);  // queued ahead, never heard: the program "dies" here
        deck.draw("lib", false);
    }
    ContextDeck again(db, 1);
    EXPECT_EQ(again.pendingCount("lib"), 2u);
    again.rollbackPending("lib");
    EXPECT_EQ(again.unplayedCount("lib"), 8u);
    EXPECT_EQ(again.playedCount("lib"), 2u);
}

TEST(ContextDeckTest, NewTracksGoIntoTheUnplayedDeckAndNeverTouchTheHistory) {
    ContextDeck deck(":memory:", 4);
    deck.sync("lib", tracks(10));
    const auto heard = play(deck, "lib", 4);
    auto members = tracks(10);
    for (const auto& extra : tracks(5, "new")) {
        members.push_back(extra);
    }
    EXPECT_EQ(deck.sync("lib", members), 5u);
    EXPECT_EQ(deck.playedCount("lib"), 4u);
    EXPECT_EQ(deck.unplayedCount("lib"), 11u);
    const auto rest = play(deck, "lib", 11);
    std::set<std::string> all(heard.begin(), heard.end());
    all.insert(rest.begin(), rest.end());
    EXPECT_EQ(all.size(), 15u);
}

TEST(ContextDeckTest, NewTracksLandAtRandomSlotsNotAllAtTheEnd) {
    int atFront = 0;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        ContextDeck deck(":memory:", seed);
        deck.sync("lib", tracks(30));
        auto members = tracks(30);
        members.push_back("fresh");
        deck.sync("lib", members);
        const auto order = deck.unplayed("lib");
        const auto where = std::find(order.begin(), order.end(), "fresh") - order.begin();
        if (where < 15) {
            ++atFront;
        }
    }
    EXPECT_GT(atFront, 3);
    EXPECT_LT(atFront, 17);
}

TEST(ContextDeckTest, RemovedTracksDisappearFromEveryState) {
    ContextDeck deck(":memory:", 4);
    deck.sync("lib", tracks(6));
    play(deck, "lib", 2);
    deck.draw("lib", false);
    deck.sync("lib", {"t0"});
    EXPECT_EQ(deck.unplayedCount("lib") + deck.pendingCount("lib") + deck.playedCount("lib"), 1u);
}

TEST(ContextDeckTest, ResetHistoryMakesEverythingUnplayedAgain) {
    ContextDeck deck(":memory:", 4);
    deck.sync("lib", tracks(12));
    play(deck, "lib", 9);
    deck.draw("lib", false);
    deck.resetHistory("lib");
    EXPECT_EQ(deck.unplayedCount("lib"), 12u);
    EXPECT_EQ(deck.playedCount("lib"), 0u);
    EXPECT_EQ(deck.pendingCount("lib"), 0u);
}

TEST(ContextDeckTest, ContextsAreIndependent) {
    ContextDeck deck(":memory:", 4);
    deck.sync("a", tracks(5));
    deck.sync("b", tracks(5));
    play(deck, "a", 5);
    EXPECT_EQ(deck.playedCount("a"), 5u);
    EXPECT_EQ(deck.unplayedCount("b"), 5u);
}

TEST(ContextDeckTest, ConfirmingAnUnknownTrackIsIgnored) {
    ContextDeck deck(":memory:", 4);
    deck.sync("a", tracks(3));
    deck.confirm("a", "not-a-member");
    deck.confirm("missing-context", "t0");
    EXPECT_EQ(deck.playedCount("a"), 0u);
}

TEST(ContextDeckTest, NonAsciiPathsRoundTrip) {
    ContextDeck deck(":memory:", 4);
    const std::vector<std::string> names{"D:/Música/Ñandú.mp3", "D:/音楽/曲.flac", "D:/a'b\"c.mp3"};
    deck.sync("lib", names);
    const auto heard = play(deck, "lib", 3);
    EXPECT_EQ(std::set<std::string>(heard.begin(), heard.end()), std::set<std::string>(names.begin(), names.end()));
}

TEST(ContextDeckTest, ALargeLibraryStaysFast) {
    ContextDeck deck(":memory:", 4);
    const auto members = tracks(20000);
    const auto begin = std::chrono::steady_clock::now();
    deck.sync("lib", members);
    for (int i = 0; i < 200; ++i) {
        const auto next = deck.draw("lib", false);
        ASSERT_TRUE(next.has_value());
        deck.confirm("lib", *next);
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    EXPECT_LT(seconds, 5.0);
    EXPECT_EQ(deck.playedCount("lib"), 200u);
}
