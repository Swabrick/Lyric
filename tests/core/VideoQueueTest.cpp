#include "Lyric/core/VideoQueue.hpp"

#include <gtest/gtest.h>

using lyric::core::VideoQueue;
using lyric::core::VideoQueueEntry;

namespace {
VideoQueueEntry e(const std::string& key) { return VideoQueueEntry{key, "title " + key, "channel", "", 60.0}; }
std::vector<std::string> keys(const VideoQueue& q) {
    std::vector<std::string> out;
    for (const auto& x : q.entries()) out.push_back(x.key);
    return out;
}
}  // namespace

TEST(VideoQueueTest, EntriesPlayInTheOrderTheyWereAdded) {
    VideoQueue q;
    EXPECT_TRUE(q.addToEnd(e("a")));
    EXPECT_TRUE(q.addToEnd(e("b")));
    EXPECT_EQ(q.takeNext()->key, "a");
    EXPECT_EQ(q.takeNext()->key, "b");
    EXPECT_FALSE(q.takeNext().has_value());
}

TEST(VideoQueueTest, APlayNextEntryGoesToTheFrontAndANewerOneBeforeIt) {
    VideoQueue q;
    q.addToEnd(e("a"));
    q.addNext(e("b"));
    q.addNext(e("c"));
    EXPECT_EQ(keys(q), (std::vector<std::string>{"c", "b", "a"}));
}

TEST(VideoQueueTest, AVideoIsNeverQueuedTwice) {
    VideoQueue q;
    q.addToEnd(e("a"));
    EXPECT_FALSE(q.addToEnd(e("a")));
    q.addToEnd(e("b"));
    q.addNext(e("b"));                       // moved to the front, not duplicated
    EXPECT_EQ(keys(q), (std::vector<std::string>{"b", "a"}));
    EXPECT_FALSE(q.addToEnd(e("")));         // nothing to open
}

TEST(VideoQueueTest, EntriesCanBeRemovedAndReordered) {
    VideoQueue q;
    for (const char* k : {"a", "b", "c", "d"}) q.addToEnd(e(k));
    EXPECT_TRUE(q.remove(1));
    EXPECT_EQ(keys(q), (std::vector<std::string>{"a", "c", "d"}));
    EXPECT_TRUE(q.move(2, 0));
    EXPECT_EQ(keys(q), (std::vector<std::string>{"d", "a", "c"}));
    EXPECT_TRUE(q.move(0, 99));              // clamped to the end
    EXPECT_EQ(keys(q), (std::vector<std::string>{"a", "c", "d"}));
    EXPECT_FALSE(q.remove(7));
    EXPECT_FALSE(q.move(7, 0));
}

TEST(VideoQueueTest, PlayingAnEntryFromTheMiddleDropsTheOnesSkipped) {
    VideoQueue q;
    for (const char* k : {"a", "b", "c", "d"}) q.addToEnd(e(k));
    EXPECT_EQ(q.takeAt(2)->key, "c");
    EXPECT_EQ(keys(q), (std::vector<std::string>{"d"}));
    EXPECT_FALSE(q.takeAt(5).has_value());
}

TEST(VideoQueueTest, TheQueueHasALimit) {
    VideoQueue q;
    for (std::size_t i = 0; i < VideoQueue::kMaxEntries + 20; ++i) q.addToEnd(e("v" + std::to_string(i)));
    EXPECT_EQ(q.size(), VideoQueue::kMaxEntries);
}

TEST(VideoQueueTest, SuggestionsSkipWhatIsQueuedPlayedOrPlayingNow) {
    VideoQueue q;
    q.addToEnd(e("queued"));
    q.markPlayed("seen");
    const std::vector<VideoQueueEntry> candidates = {e("now"), e("queued"), e("seen"), e("x"), e("x"), e("y"), e("z")};
    const auto s = q.suggestions(candidates, "now", 2);
    ASSERT_EQ(s.size(), 2u);
    EXPECT_EQ(s[0].key, "x");                // (listed twice, offered once)
    EXPECT_EQ(s[1].key, "y");
}

TEST(VideoQueueTest, ThePlayedMemoryIsBoundedAndForgetsTheOldestFirst) {
    VideoQueue q;
    for (std::size_t i = 0; i < VideoQueue::kMaxPlayed + 10; ++i) q.markPlayed("p" + std::to_string(i));
    EXPECT_FALSE(q.wasPlayed("p0"));
    EXPECT_TRUE(q.wasPlayed("p" + std::to_string(VideoQueue::kMaxPlayed + 5)));
    q.clearPlayed();
    EXPECT_FALSE(q.wasPlayed("p300"));
}
