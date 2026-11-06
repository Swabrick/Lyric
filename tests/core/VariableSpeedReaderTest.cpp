#include "Lyric/core/VariableSpeedReader.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

using lyric::core::VariableSpeedReader;

namespace {

// A source that counts up: frame n is the value n (so the position of the reader can be read off the output).
struct Counter {
    long next = 0;
    long limit = 1000000;
    bool stall = false;
    bool operator()(float* frame) {
        if (stall || next >= limit) return false;
        frame[0] = static_cast<float>(next);
        frame[1] = static_cast<float>(-next);
        ++next;
        return true;
    }
};

}  // namespace

TEST(VariableSpeedReaderTest, AtNormalSpeedItIsTheSourceItself) {
    VariableSpeedReader reader(2);
    Counter source;
    reader.start();
    float out[2];
    for (int i = 0; i < 100; ++i) {
        ASSERT_TRUE(reader.next(out, 1.0, source));
        EXPECT_FLOAT_EQ(out[0], static_cast<float>(i));
        EXPECT_FLOAT_EQ(out[1], static_cast<float>(-i));
    }
}

TEST(VariableSpeedReaderTest, FasterPlaybackMovesThroughTheSourceFaster) {
    VariableSpeedReader reader(2);
    Counter source;
    reader.start();
    float out[2] = {0, 0};
    for (int i = 0; i < 1000; ++i) ASSERT_TRUE(reader.next(out, 1.05, source));
    EXPECT_NEAR(out[0], 999 * 1.05, 0.01) << "after 1000 outputs the position is 5 % further on";
    EXPECT_NEAR(reader.sourceFramesAdvanced(), 1000 * 1.05, 1e-6);
}

TEST(VariableSpeedReaderTest, SlowerPlaybackMovesSlower) {
    VariableSpeedReader reader(2);
    Counter source;
    reader.start();
    float out[2] = {0, 0};
    for (int i = 0; i < 1000; ++i) ASSERT_TRUE(reader.next(out, 0.94, source));
    EXPECT_NEAR(out[0], 999 * 0.94, 0.01);
}

TEST(VariableSpeedReaderTest, FramesInBetweenAreInterpolated) {
    VariableSpeedReader reader(2);
    Counter source;
    reader.start();
    float out[2];
    ASSERT_TRUE(reader.next(out, 0.5, source));
    EXPECT_FLOAT_EQ(out[0], 0.0f);
    ASSERT_TRUE(reader.next(out, 0.5, source));
    EXPECT_FLOAT_EQ(out[0], 0.5f);
    ASSERT_TRUE(reader.next(out, 0.5, source));
    EXPECT_FLOAT_EQ(out[0], 1.0f);
    EXPECT_FLOAT_EQ(out[1], -1.0f) << "both channels";
}

TEST(VariableSpeedReaderTest, ASourceThatHasNothingReadyDoesNotLoseThePlace) {
    VariableSpeedReader reader(2);
    Counter source;
    reader.start();
    float out[2];
    std::vector<float> heard;
    for (int i = 0; i < 20; ++i) {
        source.stall = (i % 3 == 1);  // nothing ready every third time
        if (reader.next(out, 1.5, source)) heard.push_back(out[0]);
    }
    ASSERT_GT(heard.size(), 10u);
    for (std::size_t i = 0; i < heard.size(); ++i) EXPECT_NEAR(heard[i], static_cast<float>(i) * 1.5f, 1e-4) << "output " << i << ": stalls never skip or repeat anything";
}

TEST(VariableSpeedReaderTest, FinishHandsBackToPlainReadingWithoutAJump) {
    VariableSpeedReader reader(2);
    Counter source;
    reader.start();
    float out[2];
    for (int i = 0; i < 50; ++i) ASSERT_TRUE(reader.next(out, 1.04, source));
    const float lastBefore = out[0];
    reader.finish();
    ASSERT_TRUE(reader.next(out, 1.0, source));
    EXPECT_FALSE(reader.active());
    EXPECT_NEAR(out[0], lastBefore + 1.04f, 1.0f) << "the next frame is where the position was heading";
    // From here the caller reads the source directly: the very next source frame follows the one just handed over.
    float frame[2];
    ASSERT_TRUE(source(frame));
    EXPECT_FLOAT_EQ(frame[0], out[0] + 1.0f);
}

TEST(VariableSpeedReaderTest, AnIdleReaderMakesNothing) {
    VariableSpeedReader reader(2);
    Counter source;
    float out[2];
    EXPECT_FALSE(reader.active());
    EXPECT_FALSE(reader.next(out, 1.0, source));
}
