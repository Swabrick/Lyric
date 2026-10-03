#include "Lyric/core/CrossfadeTiming.hpp"
#include <gtest/gtest.h>

using lyric::core::isInCrossfadeWindow;

TEST(CrossfadeTimingTest, FalseWhenManyFramesRemain) {
    EXPECT_FALSE(isInCrossfadeWindow(100000, 1000));
}

TEST(CrossfadeTimingTest, TrueExactlyAtTheBoundary) {
    EXPECT_TRUE(isInCrossfadeWindow(1000, 1000));
}

TEST(CrossfadeTimingTest, TrueWellWithinTheWindow) {
    EXPECT_TRUE(isInCrossfadeWindow(200, 1000));
}

TEST(CrossfadeTimingTest, TrueAtExactlyZeroFramesRemaining) {
    EXPECT_TRUE(isInCrossfadeWindow(0, 1000));
}

TEST(CrossfadeTimingTest, FalseWhenFramesRemainingIsNegative) {
    // A negative "remaining" count means duration metadata was unreliable
    // (e.g. missing) - treat that as "don't trigger crossfade" rather
    // than misbehaving on bad input.
    EXPECT_FALSE(isInCrossfadeWindow(-5, 1000));
}
