#include "Lyric/visual/BarResampler.hpp"
#include <gtest/gtest.h>

using lyric::visual::BarSmoother;
using lyric::visual::resampleBars;

TEST(BarResamplerTest, FewerDisplayBarsKeepEveryPeak) {
    const std::vector<float> in{0.1f, 0.9f, 0.2f, 0.3f, 0.8f, 0.1f};
    const auto out = resampleBars(in, 3);
    ASSERT_EQ(out.size(), 3u);
    EXPECT_FLOAT_EQ(out[0], 0.9f);
    EXPECT_FLOAT_EQ(out[1], 0.3f);
    EXPECT_FLOAT_EQ(out[2], 0.8f);
}

TEST(BarResamplerTest, MoreDisplayBarsInterpolateSmoothly) {
    const auto out = resampleBars({0.0f, 1.0f}, 5);
    ASSERT_EQ(out.size(), 5u);
    EXPECT_FLOAT_EQ(out[0], 0.0f);
    EXPECT_FLOAT_EQ(out[2], 0.5f);
    EXPECT_FLOAT_EQ(out[4], 1.0f);
}

TEST(BarResamplerTest, SameCountIsUnchanged) {
    const std::vector<float> in{0.2f, 0.4f, 0.6f};
    EXPECT_EQ(resampleBars(in, 3), in);
}

TEST(BarResamplerTest, EmptyInputGivesSilentBars) {
    const auto out = resampleBars({}, 4);
    EXPECT_EQ(out, (std::vector<float>{0, 0, 0, 0}));
    EXPECT_TRUE(resampleBars({1.0f}, 0).empty());
}

TEST(BarSmootherTest, RisesAtOnceAndFallsGradually) {
    BarSmoother smoother(0.5f);
    EXPECT_FLOAT_EQ(smoother.apply({1.0f})[0], 1.0f);
    EXPECT_FLOAT_EQ(smoother.apply({0.0f})[0], 0.5f);
    EXPECT_FLOAT_EQ(smoother.apply({0.0f})[0], 0.25f);
}

TEST(BarSmootherTest, ChangingTheBarCountRestartsFromSilence) {
    BarSmoother smoother(0.5f);
    smoother.apply({1.0f, 1.0f});
    const auto& out = smoother.apply({0.0f, 0.0f, 0.0f});
    ASSERT_EQ(out.size(), 3u);
    EXPECT_FLOAT_EQ(out[2], 0.0f);
}

TEST(BarSmootherTest, ValuesAreClampedToTheUnitRange) {
    BarSmoother smoother;
    EXPECT_FLOAT_EQ(smoother.apply({3.0f, -2.0f})[0], 1.0f);
    EXPECT_FLOAT_EQ(smoother.apply({3.0f, -2.0f})[1], 0.0f);
}
