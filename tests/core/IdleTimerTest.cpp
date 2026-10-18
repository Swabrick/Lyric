#include "Lyric/core/IdleTimer.hpp"
#include <gtest/gtest.h>

using lyric::core::IdleTimer;

TEST(IdleTimerTest, BecomesIdleAfterTheTimeoutWhilePlaying) {
    IdleTimer timer;
    timer.setTimeoutSeconds(10);
    timer.input(0);
    EXPECT_FALSE(timer.update(9999, true));
    EXPECT_TRUE(timer.update(10000, true));
}

TEST(IdleTimerTest, InputEndsTheIdleState) {
    IdleTimer timer;
    timer.setTimeoutSeconds(5);
    timer.input(0);
    ASSERT_TRUE(timer.update(6000, true));
    timer.input(6100);
    EXPECT_FALSE(timer.idle());
    EXPECT_FALSE(timer.update(6200, true));
    EXPECT_TRUE(timer.update(11100, true));
}

TEST(IdleTimerTest, StaysIdleWithoutInputSoTheCanvasCannotFlicker) {
    IdleTimer timer;
    timer.setTimeoutSeconds(5);
    timer.input(0);
    for (std::int64_t t = 5000; t < 60000; t += 250) {
        EXPECT_TRUE(timer.update(t, true));
    }
}

TEST(IdleTimerTest, NeverIdleWhileNothingIsPlaying) {
    IdleTimer timer;
    timer.setTimeoutSeconds(5);
    timer.input(0);
    EXPECT_FALSE(timer.update(100000, false));
}

TEST(IdleTimerTest, TheCountdownStartsWhenPlaybackStarts) {
    IdleTimer timer;
    timer.setTimeoutSeconds(5);
    timer.input(0);
    timer.update(100000, false);          // paused for ages
    EXPECT_FALSE(timer.update(102000, true));  // resumed 2 s ago
    EXPECT_TRUE(timer.update(105000, true));
}

TEST(IdleTimerTest, PausingLeavesTheIdleState) {
    IdleTimer timer;
    timer.setTimeoutSeconds(5);
    timer.input(0);
    ASSERT_TRUE(timer.update(6000, true));
    EXPECT_FALSE(timer.update(6100, false));
}

TEST(IdleTimerTest, ZeroDisablesTheCanvas) {
    IdleTimer timer;
    timer.setTimeoutSeconds(0);
    timer.input(0);
    EXPECT_FALSE(timer.update(1000000, true));
}
