#include <cstdint>
#include "Lyric/core/RingBuffer.hpp"
#include <gtest/gtest.h>

using lyric::core::RingBuffer;

TEST(RingBufferTest, StartsEmpty) {
    RingBuffer<int> rb(4);
    EXPECT_TRUE(rb.empty());
    EXPECT_EQ(rb.size(), 0u);
}

TEST(RingBufferTest, PushThenPopReturnsSameValue) {
    RingBuffer<int> rb(4);
    ASSERT_TRUE(rb.push(42));

    int out = 0;
    ASSERT_TRUE(rb.pop(out));
    EXPECT_EQ(out, 42);
    EXPECT_TRUE(rb.empty());
}

TEST(RingBufferTest, PreservesFIFOOrder) {
    RingBuffer<int> rb(8);
    for (int i = 0; i < 5; ++i) {
        ASSERT_TRUE(rb.push(i));
    }

    for (int i = 0; i < 5; ++i) {
        int out = -1;
        ASSERT_TRUE(rb.pop(out));
        EXPECT_EQ(out, i);
    }
}

TEST(RingBufferTest, ReportsFullAndRejectsPushWhenFull) {
    // Capacity 4 holds at most 3 usable slots - one slot always stays
    // empty so "full" and "empty" can be told apart.
    RingBuffer<int> rb(4);
    EXPECT_TRUE(rb.push(1));
    EXPECT_TRUE(rb.push(2));
    EXPECT_TRUE(rb.push(3));
    EXPECT_TRUE(rb.full());
    EXPECT_FALSE(rb.push(4)); // rejected - buffer is full
}

TEST(RingBufferTest, PopOnEmptyBufferFails) {
    RingBuffer<int> rb(4);
    int out = 0;
    EXPECT_FALSE(rb.pop(out));
}

TEST(RingBufferTest, WrapsAroundCorrectly) {
    RingBuffer<int> rb(4); // 3 usable slots
    int out = 0;

    ASSERT_TRUE(rb.push(1));
    ASSERT_TRUE(rb.push(2));
    ASSERT_TRUE(rb.pop(out));  // removes 1, out == 1
    ASSERT_TRUE(rb.push(3));   // wraps the write index around
    ASSERT_TRUE(rb.push(4));

    ASSERT_TRUE(rb.pop(out));
    EXPECT_EQ(out, 2);
    ASSERT_TRUE(rb.pop(out));
    EXPECT_EQ(out, 3);
    ASSERT_TRUE(rb.pop(out));
    EXPECT_EQ(out, 4);
    EXPECT_TRUE(rb.empty());
}

TEST(RingBufferTest, TotalPoppedCountsEverySuccessfulPopAndNeverGoesBack) {
    lyric::core::RingBuffer<int> buffer(4);  // 3 usable slots, so it wraps quickly
    EXPECT_EQ(buffer.totalPopped(), 0u);

    int out = 0;
    EXPECT_FALSE(buffer.pop(out));  // an empty pop is not counted
    EXPECT_EQ(buffer.totalPopped(), 0u);

    std::uint64_t last = 0;
    for (int round = 0; round < 10; ++round) {
        ASSERT_TRUE(buffer.push(round));
        ASSERT_TRUE(buffer.push(round + 100));
        ASSERT_TRUE(buffer.pop(out));
        ASSERT_TRUE(buffer.pop(out));
        EXPECT_GT(buffer.totalPopped(), last);
        last = buffer.totalPopped();
    }
    EXPECT_EQ(buffer.totalPopped(), 20u);  // 10 rounds x 2 pops, across several wraps of the ring
}

// --- popFrame: a frame is taken whole or not at all -------------------------------
// Regression: the decoder pushes samples one at a time, so the left sample can be
// there while the right one is not. Taking only the left sample shifted every later
// frame by one sample (left and right swapped for the rest of the track).

#include "Lyric/core/FramePop.hpp"

#include <atomic>
#include <thread>

using lyric::core::popFrame;

TEST(FramePopTest, RefusesAHalfPushedFrameAndLeavesItInTheBuffer) {
    RingBuffer<float> rb(16);
    ASSERT_TRUE(rb.push(1.0f));  // the left sample only
    float frame[2] = {0.0f, 0.0f};
    EXPECT_FALSE(popFrame(rb, frame, 2));
    EXPECT_EQ(rb.size(), 1u) << "nothing may be consumed from an incomplete frame";

    ASSERT_TRUE(rb.push(2.0f));  // the right sample arrives
    ASSERT_TRUE(popFrame(rb, frame, 2));
    EXPECT_EQ(frame[0], 1.0f);
    EXPECT_EQ(frame[1], 2.0f);
    EXPECT_TRUE(rb.empty());
}

TEST(FramePopTest, FramesStayAlignedWhileAProducerPushesOneSampleAtATime) {
    constexpr int kFrames = 20000;
    RingBuffer<float> rb(256);
    std::atomic<bool> done{false};
    std::thread producer([&] {
        for (int i = 0; i < kFrames; ++i) {
            const float left = static_cast<float>(i);
            const float right = static_cast<float>(i) + 0.5f;
            while (!rb.push(left)) {
                std::this_thread::yield();
            }
            if (i % 7 == 0) {
                std::this_thread::yield();  // widen the window between the two halves of the frame
            }
            while (!rb.push(right)) {
                std::this_thread::yield();
            }
        }
        done = true;
    });

    int seen = 0;
    int misaligned = 0;
    float frame[2];
    while (seen < kFrames) {
        if (popFrame(rb, frame, 2)) {
            if (frame[0] != static_cast<float>(seen) || frame[1] != static_cast<float>(seen) + 0.5f) {
                ++misaligned;
            }
            ++seen;
        } else if (done && rb.empty()) {
            break;
        } else {
            std::this_thread::yield();
        }
    }
    producer.join();
    EXPECT_EQ(seen, kFrames);
    EXPECT_EQ(misaligned, 0);
}
