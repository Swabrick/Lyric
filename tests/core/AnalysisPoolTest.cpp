#include "Lyric/core/AnalysisPool.hpp"
#include "Lyric/core/FileFingerprint.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace lyric::core;
namespace fs = std::filesystem;

TEST(AnalysisPoolTest, NeverRunsMoreTasksAtOnceThanItHasWorkers) {
    AnalysisPool pool(2);
    std::atomic<int> running{0}, maxRunning{0}, done{0};
    for (int i = 0; i < 20; ++i) {
        pool.submit([&] {
            const int now = ++running;
            int seen = maxRunning.load();
            while (now > seen && !maxRunning.compare_exchange_weak(seen, now)) {}
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
            --running;
            ++done;
        });
    }
    while (done.load() < 20) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    EXPECT_LE(maxRunning.load(), 2);
    EXPECT_EQ(maxRunning.load(), 2);   // and it does use both
    EXPECT_LE(pool.peakConcurrency(), 2u);
}

TEST(AnalysisPoolTest, TasksStartInTheOrderTheyWereSubmitted) {
    AnalysisPool pool(1);
    std::mutex m;
    std::vector<int> order;
    std::atomic<int> done{0};
    for (int i = 0; i < 10; ++i) pool.submit([&, i] { std::lock_guard<std::mutex> l(m); order.push_back(i); ++done; });
    while (done.load() < 10) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    EXPECT_EQ(order, (std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9}));
}

TEST(AnalysisPoolTest, QueuedTasksAreDroppedWhenThePoolGoesAway) {
    std::atomic<int> ran{0};
    {
        AnalysisPool pool(1);
        for (int i = 0; i < 50; ++i) pool.submit([&] { std::this_thread::sleep_for(std::chrono::milliseconds(5)); ++ran; });
        std::this_thread::sleep_for(std::chrono::milliseconds(12));
    }   // destroyed with most of the work still queued: must not hang or run it all
    EXPECT_LT(ran.load(), 50);
}

TEST(AnalysisPoolTest, TheDefaultIsOneOrTwoWorkers) {
    EXPECT_GE(AnalysisPool::defaultWorkers(), 1u);
    EXPECT_LE(AnalysisPool::defaultWorkers(), 2u);
}

TEST(FileFingerprintTest, TheSameContentGivesTheSameFingerprintWhereverItIs) {
    const fs::path a = fs::temp_directory_path() / "lyric_fp_a.bin", b = fs::temp_directory_path() / "lyric_fp_b.bin";
    {
        std::ofstream(a, std::ios::binary) << std::string(100000, 'x') << "tail";
        fs::copy_file(a, b, fs::copy_options::overwrite_existing);
    }
    EXPECT_FALSE(fileFingerprint(a.string()).empty());
    EXPECT_EQ(fileFingerprint(a.string()), fileFingerprint(b.string()));
    {
        std::ofstream(b, std::ios::binary) << std::string(100000, 'x') << "TAIL";   // the end differs
    }
    EXPECT_NE(fileFingerprint(a.string()), fileFingerprint(b.string()));
    fs::remove(a);
    fs::remove(b);
    EXPECT_TRUE(fileFingerprint("does/not/exist").empty());
}

TEST(FileFingerprintTest, SmallFilesWork) {
    const fs::path a = fs::temp_directory_path() / "lyric_fp_small.bin";
    { std::ofstream(a, std::ios::binary) << "tiny"; }
    EXPECT_FALSE(fileFingerprint(a.string()).empty());
    fs::remove(a);
}
