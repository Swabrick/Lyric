#include "Lyric/video/OverlayVisibility.hpp"
#include <gtest/gtest.h>

using lyric::video::OverlayVisibility;

TEST(OverlayVisibilityTest, ShownAtFirstThenHidesAfterTheQuietPeriod) {
    OverlayVisibility o;
    o.setHideAfterSeconds(3);
    o.activity(0);
    EXPECT_TRUE(o.update(2999));
    EXPECT_FALSE(o.update(3000));
}

TEST(OverlayVisibilityTest, MovementBringsItBackAndRestartsTheCountdown) {
    OverlayVisibility o;
    o.setHideAfterSeconds(3);
    o.activity(0);
    ASSERT_FALSE(o.update(3500));
    o.activity(4000);
    EXPECT_TRUE(o.visible());
    EXPECT_TRUE(o.update(6900));
    EXPECT_FALSE(o.update(7000));
}

TEST(OverlayVisibilityTest, NeverHidesWhilePaused) {
    OverlayVisibility o;
    o.setHideAfterSeconds(3);
    o.activity(0);
    o.setPaused(true);
    EXPECT_TRUE(o.update(60000));
}

TEST(OverlayVisibilityTest, TheCountdownRestartsWhenPlaybackResumes) {
    OverlayVisibility o;
    o.setHideAfterSeconds(3);
    o.activity(0);
    o.setPaused(true);
    o.update(60000);
    o.setPaused(false);
    EXPECT_TRUE(o.update(61000));
    EXPECT_FALSE(o.update(63100));
}

TEST(OverlayVisibilityTest, StaysWhileAMenuIsOpenOrThePointerIsOnTheControls) {
    OverlayVisibility o;
    o.setHideAfterSeconds(3);
    o.activity(0);
    o.setMenuOpen(true);
    EXPECT_TRUE(o.update(10000));
    o.setMenuOpen(false);
    o.setPointerOnControls(true);
    EXPECT_TRUE(o.update(20000));
    o.setPointerOnControls(false);
    EXPECT_TRUE(o.update(21000));
    EXPECT_FALSE(o.update(23100));
}

TEST(OverlayVisibilityTest, ZeroSecondsMeansAlwaysVisible) {
    OverlayVisibility o;
    o.setHideAfterSeconds(0);
    o.activity(0);
    EXPECT_TRUE(o.update(1000000));
}

TEST(OverlayVisibilityTest, TheCursorFollowsTheControls) {
    OverlayVisibility o;
    o.setHideAfterSeconds(1);
    o.activity(0);
    EXPECT_TRUE(o.cursorVisible());
    o.update(2000);
    EXPECT_FALSE(o.cursorVisible());
}
