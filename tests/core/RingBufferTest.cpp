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
