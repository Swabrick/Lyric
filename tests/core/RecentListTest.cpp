#include "Lyric/core/RecentList.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

using lyric::core::kMaxRecentSearches;
using lyric::core::pushRecentFifo;

namespace {
const auto same = [](const std::string& a, const std::string& b) { return a == b; };
}

TEST(RecentListTest, NewestFirst) {
    std::vector<std::string> list;
    pushRecentFifo(list, std::string("a"), same);
    pushRecentFifo(list, std::string("b"), same);
    EXPECT_EQ(list, (std::vector<std::string>{"b", "a"}));
}

TEST(RecentListTest, TheLimitIsFifteen) {
    EXPECT_EQ(kMaxRecentSearches, 15u);
}

TEST(RecentListTest, TheOldestEntryIsDroppedFirstWhenTheListPassesTheLimit) {
    std::vector<std::string> list;
    for (int i = 1; i <= 15; ++i) pushRecentFifo(list, "s" + std::to_string(i), same);
    ASSERT_EQ(list.size(), 15u);
    EXPECT_EQ(list.back(), "s1");    // first in ...
    pushRecentFifo(list, std::string("s16"), same);
    ASSERT_EQ(list.size(), 15u);
    EXPECT_EQ(list.front(), "s16");
    EXPECT_EQ(list.back(), "s2");    // ... first out: s1 is gone, s2 is now the oldest
    pushRecentFifo(list, std::string("s17"), same);
    EXPECT_EQ(list.back(), "s3");
}

TEST(RecentListTest, SearchingTheSameThingAgainMovesItToTheFrontWithoutUsingASlot) {
    std::vector<std::string> list;
    for (int i = 1; i <= 15; ++i) pushRecentFifo(list, "s" + std::to_string(i), same);
    pushRecentFifo(list, std::string("s5"), same);
    ASSERT_EQ(list.size(), 15u);
    EXPECT_EQ(list.front(), "s5");
    EXPECT_EQ(list.back(), "s1");    // nothing was dropped: the list did not grow
    EXPECT_EQ(std::count(list.begin(), list.end(), "s5"), 1);
}

TEST(RecentListTest, ACustomLimitIsHonoured) {
    std::vector<int> list;
    const auto sameInt = [](int a, int b) { return a == b; };
    for (int i = 0; i < 10; ++i) pushRecentFifo(list, i, sameInt, 3);
    EXPECT_EQ(list, (std::vector<int>{9, 8, 7}));
}
