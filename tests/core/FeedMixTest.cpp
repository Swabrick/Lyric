#include "Lyric/core/FeedMix.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

using lyric::core::weaveByRatio;

namespace {
std::vector<std::string> many(const std::string& prefix, int n) {
    std::vector<std::string> v;
    for (int i = 0; i < n; ++i) v.push_back(prefix + std::to_string(i));
    return v;
}
int countStarting(const std::vector<std::string>& v, char c, std::size_t upTo) {
    int n = 0;
    for (std::size_t i = 0; i < std::min(upTo, v.size()); ++i) n += (v[i][0] == c);
    return n;
}
} // namespace

TEST(FeedMixTest, SixtyPercentMeansThreeOfEveryFirstFive) {
    const auto out = weaveByRatio(many("m", 30), many("y", 30), 60);
    ASSERT_EQ(out.size(), 60u);
    EXPECT_EQ(out[0], "m0") << "the leaning list goes first";
    EXPECT_EQ(countStarting(out, 'm', 5), 3);
    EXPECT_EQ(countStarting(out, 'm', 10), 6);
    EXPECT_EQ(countStarting(out, 'm', 20), 12);
}

TEST(FeedMixTest, EachListKeepsItsOwnOrder) {
    const auto out = weaveByRatio(many("m", 8), many("y", 8), 60);
    int nextM = 0, nextY = 0;
    for (const auto& s : out) {
        if (s[0] == 'm') EXPECT_EQ(s, "m" + std::to_string(nextM++));
        else EXPECT_EQ(s, "y" + std::to_string(nextY++));
    }
    EXPECT_EQ(nextM, 8);
    EXPECT_EQ(nextY, 8);
}

TEST(FeedMixTest, WhenOneListRunsOutTheOtherContinues) {
    const auto out = weaveByRatio(many("m", 2), many("y", 6), 60);
    EXPECT_EQ(out.size(), 8u);
    EXPECT_EQ(out.back()[0], 'y');
    const auto only = weaveByRatio(std::vector<std::string>{}, many("y", 3), 60);
    EXPECT_EQ(only, many("y", 3));
    EXPECT_TRUE(weaveByRatio(std::vector<std::string>{}, std::vector<std::string>{}, 60).empty());
}

TEST(FeedMixTest, TheExtremesTakeOneListOnly) {
    const auto all = weaveByRatio(many("m", 3), many("y", 3), 100);
    EXPECT_EQ(countStarting(all, 'm', 3), 3);
    const auto none = weaveByRatio(many("m", 3), many("y", 3), 0);
    EXPECT_EQ(countStarting(none, 'y', 3), 3);
    EXPECT_EQ(weaveByRatio(many("m", 2), many("y", 2), 250).front(), "m0") << "out-of-range percentages are clamped";
}
