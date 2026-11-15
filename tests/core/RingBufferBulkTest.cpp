// The bulk push/pop operations added for speed: they must behave exactly like the per-item calls.

#include "Lyric/core/RingBuffer.hpp"

#include <gtest/gtest.h>

#include <numeric>
#include <thread>
#include <vector>

using lyric::core::RingBuffer;

TEST(RingBufferBulkTest, PushManyThenPopManyRoundTrips) {
    RingBuffer<float> ring(16);  // 15 usable
    std::vector<float> in(10);
    std::iota(in.begin(), in.end(), 1.0f);
    EXPECT_EQ(ring.pushMany(in.data(), in.size()), 10u);
    EXPECT_EQ(ring.size(), 10u);
    std::vector<float> out(10, 0.0f);
    EXPECT_EQ(ring.popMany(out.data(), out.size()), 10u);
    EXPECT_EQ(in, out);
    EXPECT_TRUE(ring.empty());
    EXPECT_EQ(ring.totalPopped(), 10u);
}

TEST(RingBufferBulkTest, PushManyStopsAtTheFreeSpace) {
    RingBuffer<float> ring(8);  // 7 usable
    std::vector<float> in(20, 1.0f);
    EXPECT_EQ(ring.pushMany(in.data(), in.size()), 7u);
    EXPECT_EQ(ring.pushMany(in.data(), in.size()), 0u);
    float one = 0.0f;
    EXPECT_TRUE(ring.pop(one));
    EXPECT_EQ(ring.pushMany(in.data(), in.size()), 1u);
}

TEST(RingBufferBulkTest, PopManyReturnsOnlyWhatIsThere) {
    RingBuffer<float> ring(8);
    const float in[3] = {1, 2, 3};
    ring.pushMany(in, 3);
    float out[8] = {};
    EXPECT_EQ(ring.popMany(out, 8), 3u);
    EXPECT_EQ(out[2], 3.0f);
    EXPECT_EQ(ring.popMany(out, 8), 0u);
}

TEST(RingBufferBulkTest, WrapsAroundTheEndCorrectly) {
    RingBuffer<float> ring(8);
    float scratch[8];
    float next = 0.0f;
    // Many rounds of odd-sized bulk operations force every wrap position.
    for (int round = 0; round < 200; ++round) {
        float in[5];
        for (float& v : in) v = next++;
        ASSERT_EQ(ring.pushMany(in, 5), 5u);
        float out[5];
        ASSERT_EQ(ring.popMany(out, 5), 5u);
        for (int i = 0; i < 5; ++i) ASSERT_EQ(out[i], in[i]) << "round " << round;
        (void)scratch;
    }
}

TEST(RingBufferBulkTest, MixesWithSingleItemCalls) {
    RingBuffer<float> ring(8);
    ring.push(1.0f);
    const float two[2] = {2.0f, 3.0f};
    ring.pushMany(two, 2);
    float a = 0.0f;
    EXPECT_TRUE(ring.pop(a));
    EXPECT_EQ(a, 1.0f);
    float out[2];
    EXPECT_EQ(ring.popMany(out, 2), 2u);
    EXPECT_EQ(out[1], 3.0f);
}

TEST(RingBufferBulkTest, ProducerAndConsumerThreadsSeeEveryItemInOrder) {
    RingBuffer<float> ring(1024);
    constexpr int kTotal = 400000;
    std::thread producer([&] {
        std::vector<float> chunk(37);
        int sent = 0;
        while (sent < kTotal) {
            const int n = std::min<int>(37, kTotal - sent);
            for (int i = 0; i < n; ++i) chunk[static_cast<std::size_t>(i)] = static_cast<float>(sent + i);
            int done = 0;
            while (done < n) {
                done += static_cast<int>(ring.pushMany(chunk.data() + done, static_cast<std::size_t>(n - done)));
            }
            sent += n;
        }
    });
    int expected = 0;
    std::vector<float> got(101);
    while (expected < kTotal) {
        const std::size_t n = ring.popMany(got.data(), got.size());
        for (std::size_t i = 0; i < n; ++i) {
            ASSERT_EQ(got[i], static_cast<float>(expected)) << "at " << expected;
            ++expected;
        }
    }
    producer.join();
}
