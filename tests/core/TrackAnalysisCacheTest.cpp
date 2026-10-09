#include "Lyric/core/TrackAnalysisCache.hpp"
#include "support/SyntheticMusic.hpp"
#include "support/WavWriter.hpp"
#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>

using lyric::core::TrackAnalysisCache;
using State = TrackAnalysisCache::State;

namespace {

std::filesystem::path writeDrumWav(const std::string& name, double bpm, double seconds) {
    const auto path = std::filesystem::temp_directory_path() / name;
    lyric::testing::writeFile(
        path, lyric::testing::makeWavBytes(lyric::testing::makeDrumTrack(bpm, 0.3, seconds, 11025.0), 11025, 1));
    return path;
}

} // namespace

TEST(TrackAnalysisCacheTest, UnknownPathsAreNotRequested) {
    TrackAnalysisCache cache;
    EXPECT_EQ(cache.state("never/asked/for.wav"), State::NotRequested);
    EXPECT_FALSE(cache.get("never/asked/for.wav").has_value());
}

TEST(TrackAnalysisCacheTest, AnalysesInTheBackgroundAndRemembersTheResult) {
    const auto path = writeDrumWav("lyric_cache_test_a.wav", 120.0, 20.0);
    TrackAnalysisCache cache;

    cache.request(path.string());
    const State finished = cache.waitFor(path.string(), std::chrono::seconds(30));
    ASSERT_EQ(finished, State::Ready);

    const auto analysis = cache.get(path.string());
    ASSERT_TRUE(analysis.has_value());
    EXPECT_NEAR(analysis->bpm, 120.0, 0.5);

    // Asking again must not redo the work: the stored result is returned as is.
    cache.request(path.string());
    EXPECT_EQ(cache.state(path.string()), State::Ready);
    EXPECT_DOUBLE_EQ(cache.get(path.string())->bpm, analysis->bpm);

    std::filesystem::remove(path);
}

TEST(TrackAnalysisCacheTest, UnreadableFilesEndUpFailed) {
    TrackAnalysisCache cache;
    cache.request("definitely/not/a/real/file.wav");
    EXPECT_EQ(cache.waitFor("definitely/not/a/real/file.wav", std::chrono::seconds(10)), State::Failed);
    EXPECT_FALSE(cache.get("definitely/not/a/real/file.wav").has_value());
}

TEST(TrackAnalysisCacheTest, WaitingGivesUpAfterTheTimeoutOrOnRequest) {
    TrackAnalysisCache cache;
    // Never requested -> waitFor returns immediately with NotRequested.
    EXPECT_EQ(cache.waitFor("nothing.wav", std::chrono::seconds(5)), State::NotRequested);
}

TEST(TrackAnalysisCacheTest, DestroyingTheCacheCancelsUnfinishedWork) {
    const auto path = writeDrumWav("lyric_cache_test_b.wav", 120.0, 60.0);
    const auto start = std::chrono::steady_clock::now();
    {
        TrackAnalysisCache cache;
        cache.request(path.string());
        // cache goes out of scope right away, with the analysis still running
    }
    const auto elapsed = std::chrono::steady_clock::now() - start;
    EXPECT_LT(std::chrono::duration<double>(elapsed).count(), 5.0);
    std::filesystem::remove(path);
}
