// Measuring a file's loudness, and remembering it across runs.

#include "Lyric/core/LoudnessMeter.hpp"
#include "Lyric/core/TrackLoudness.hpp"
#include "support/SyntheticMusic.hpp"
#include "support/WavWriter.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

using namespace lyric::core;
namespace fs = std::filesystem;

namespace {

std::string writeSine(const std::string& name, double hz, double amp, double seconds, int rate = 44100, int channels = 2) {
    const fs::path path = fs::temp_directory_path() / name;
    lyric::testing::writeFile(path, lyric::testing::makeWavBytes(lyric::testing::makeSineSamples(hz, amp, rate, seconds, channels), rate, channels));
    return path.string();
}

}  // namespace

TEST(TrackLoudnessTest, MeasuresASineAndMatchesTheMeterDirectly) {
    const auto path = writeSine("lyric_loud_a.wav", 997.0, 0.1, 6.0);
    const auto info = analyzeFileLoudness(path);
    ASSERT_TRUE(info.has_value());
    ASSERT_TRUE(info->integratedLufs.has_value());

    LoudnessMeter meter(44100, 2);
    const auto samples = lyric::testing::makeSineSamples(997.0, 0.1, 44100, 6.0, 2);
    meter.process(samples.data(), samples.size() / 2);
    ASSERT_TRUE(meter.integratedLoudness().has_value());
    EXPECT_NEAR(*info->integratedLufs, *meter.integratedLoudness(), 0.05);
    EXPECT_NEAR(info->samplePeak, 0.1, 0.002);
    EXPECT_GE(info->truePeak, info->samplePeak);
    EXPECT_NEAR(info->durationSeconds, 6.0, 0.05);
    EXPECT_TRUE(info->complete);
    fs::remove(path);
}

TEST(TrackLoudnessTest, ALouderCopyMeasuresLouderByTheSameAmount) {
    const auto quiet = writeSine("lyric_loud_q.wav", 997.0, 0.05, 5.0);
    const auto loud = writeSine("lyric_loud_l.wav", 997.0, 0.5, 5.0);
    const auto q = analyzeFileLoudness(quiet);
    const auto l = analyzeFileLoudness(loud);
    ASSERT_TRUE(q && l && q->integratedLufs && l->integratedLufs);
    EXPECT_NEAR(*l->integratedLufs - *q->integratedLufs, 20.0, 0.1);
    fs::remove(quiet);
    fs::remove(loud);
}

TEST(TrackLoudnessTest, ASteadyToneHasAlmostNoLoudnessRange) {
    const auto path = writeSine("lyric_loud_r.wav", 997.0, 0.1, 12.0);
    const auto info = analyzeFileLoudness(path);
    ASSERT_TRUE(info && info->loudnessRangeLu);
    EXPECT_LT(*info->loudnessRangeLu, 0.3);
    fs::remove(path);
}

TEST(TrackLoudnessTest, AnUnreadableFileGivesNothing) {
    EXPECT_FALSE(analyzeFileLoudness("definitely/not/a/real/file.wav").has_value());
}

TEST(TrackLoudnessTest, CancellingStopsTheAnalysis) {
    const auto path = writeSine("lyric_loud_c.wav", 440.0, 0.1, 30.0);
    EXPECT_FALSE(analyzeFileLoudness(path, [] { return false; }).has_value());
    fs::remove(path);
}

TEST(LoudnessCacheTest, MeasuresInTheBackgroundAndAnswersFromMemoryAfterwards) {
    const auto path = writeSine("lyric_loudc_a.wav", 997.0, 0.1, 3.0);
    LoudnessCache cache;
    EXPECT_EQ(cache.state(path), LoudnessCache::State::NotRequested);
    cache.request(path);
    EXPECT_EQ(cache.waitFor(path, std::chrono::seconds(20)), LoudnessCache::State::Ready);
    ASSERT_TRUE(cache.get(path).has_value());
    fs::remove(path);
}

TEST(LoudnessCacheTest, ResultsAreRememberedAcrossRunsWhileTheFileIsUnchanged) {
    const auto path = writeSine("lyric_loudc_b.wav", 997.0, 0.1, 3.0);
    const std::string store = (fs::temp_directory_path() / "lyric_loudness_store_test.txt").string();
    fs::remove(store);
    double first = 0.0;
    {
        LoudnessCache cache;
        cache.setStoreFile(store);
        cache.request(path);
        ASSERT_EQ(cache.waitFor(path, std::chrono::seconds(20)), LoudnessCache::State::Ready);
        first = *cache.get(path)->integratedLufs;
    }
    // A second "run": the value comes from the store with no decode (it is Ready at once).
    {
        LoudnessCache cache;
        cache.setStoreFile(store);
        cache.request(path);
        EXPECT_EQ(cache.state(path), LoudnessCache::State::Ready);
        EXPECT_NEAR(*cache.get(path)->integratedLufs, first, 1e-3);
    }
    // The file is replaced by a different one: the stored value must not be trusted.
    writeSine("lyric_loudc_b.wav", 997.0, 0.4, 5.0);
    {
        LoudnessCache cache;
        cache.setStoreFile(store);
        cache.request(path);
        ASSERT_EQ(cache.waitFor(path, std::chrono::seconds(20)), LoudnessCache::State::Ready);
        EXPECT_GT(*cache.get(path)->integratedLufs, first + 6.0);
    }
    fs::remove(path);
    fs::remove(store);
}

TEST(LoudnessCacheTest, StreamsAreNeverMeasured) {
    LoudnessCache cache;
    cache.request("https://example.com/stream.mp3");
    EXPECT_EQ(cache.state("https://example.com/stream.mp3"), LoudnessCache::State::Failed);
}

TEST(LoudnessCacheTest, AGarbledStoreIsIgnoredNotFatal) {
    const std::string store = (fs::temp_directory_path() / "lyric_loudness_garbled.txt").string();
    {
        std::ofstream out(store);
        out << "this is not a record\nL2|x\nL1|1|2|3|4|5|6|7|old version\n";
    }
    LoudnessCache cache;
    cache.setStoreFile(store);
    EXPECT_EQ(cache.state("anything"), LoudnessCache::State::NotRequested);
    fs::remove(store);
}

TEST(LoudnessCacheTest, InsertedMeasurementsAreServedWithoutDecoding) {
    LoudnessCache cache;
    TrackLoudnessInfo info;
    info.integratedLufs = -14.0;
    info.complete = true;
    cache.insert("some/file.flac", info);
    ASSERT_TRUE(cache.get("some/file.flac").has_value());
    EXPECT_DOUBLE_EQ(*cache.get("some/file.flac")->integratedLufs, -14.0);
}
