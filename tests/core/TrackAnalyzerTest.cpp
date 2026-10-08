#include "Lyric/core/TrackAnalyzer.hpp"
#include "support/SyntheticMusic.hpp"
#include "support/WavWriter.hpp"
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <vector>

using lyric::core::analyzeFile;
using lyric::core::TrackAnalysis;
using lyric::core::TrackAnalyzer;

namespace {

constexpr int kRate = 22050;
constexpr double kSeconds = 40.0;

// Stereo "song": 120 BPM drums (first kick at 0.4 s) over a C major progression.
std::vector<float> makeSong() {
    const auto drums = lyric::testing::makeDrumTrack(120.0, 0.4, kSeconds, kRate);
    const auto chords =
        lyric::testing::makeLoopedProgression(lyric::testing::cMajorProgression(), 2.0, kSeconds, kRate);
    std::vector<float> stereo(drums.size() * 2);
    for (std::size_t i = 0; i < drums.size(); ++i) {
        const float mixed = 0.6f * drums[i] + 0.8f * chords[i];
        stereo[i * 2] = mixed;
        stereo[i * 2 + 1] = mixed;
    }
    return stereo;
}

double phaseError(double estimated, double expected, double period) {
    double d = std::fmod(estimated - expected, period);
    if (d > period / 2) d -= period;
    if (d < -period / 2) d += period;
    return std::abs(d);
}

TrackAnalysis analyseInChunks(const std::vector<float>& stereo, std::size_t chunkFrames) {
    TrackAnalyzer analyzer(kRate, 2);
    const std::size_t totalFrames = stereo.size() / 2;
    for (std::size_t done = 0; done < totalFrames; done += chunkFrames) {
        analyzer.process(stereo.data() + done * 2, std::min(chunkFrames, totalFrames - done));
    }
    return analyzer.finish();
}

} // namespace

TEST(TrackAnalyzerTest, AnalysesTempoBeatsKeyLoudnessAndPeakInOnePass) {
    const auto song = makeSong();
    const TrackAnalysis a = analyseInChunks(song, 4096);

    EXPECT_NEAR(a.durationSeconds, kSeconds, 1e-6);
    EXPECT_NEAR(a.bpm, 120.0, 0.5);
    EXPECT_GT(a.bpmConfidence, 0.3);   // chord changes add some onset noise, so below a bare drum loop's ~0.99
    EXPECT_NEAR(a.beatPeriodSeconds, 0.5, 0.005);

    // Beat grid near the start: kicks at 0.4 + 0.5k.
    ASSERT_TRUE(a.openingBeatSeconds.has_value());
    EXPECT_LT(phaseError(*a.openingBeatSeconds, 0.4, 0.5), 0.02);

    // Beat grid near the END: the last kick at or before 40.0 s is at 39.9.
    ASSERT_TRUE(a.closingBeatSeconds.has_value());
    EXPECT_NEAR(*a.closingBeatSeconds, 39.9, 0.03);

    ASSERT_TRUE(a.openingKey.has_value());
    ASSERT_TRUE(a.closingKey.has_value());
    EXPECT_EQ(a.openingKey->key.name(), "C major");
    EXPECT_EQ(a.closingKey->key.name(), "C major");

    ASSERT_TRUE(a.loudnessLufs.has_value());
    EXPECT_LT(*a.loudnessLufs, 0.0);
    EXPECT_GT(*a.loudnessLufs, -40.0);

    float expectedPeak = 0.0f;
    for (float v : song) {
        expectedPeak = std::max(expectedPeak, std::abs(v));
    }
    EXPECT_NEAR(a.peak, static_cast<double>(expectedPeak), 1e-6);
}

TEST(TrackAnalyzerTest, ChunkSizeDoesNotChangeTheResult) {
    const auto song = makeSong();
    const TrackAnalysis whole = analyseInChunks(song, song.size() / 2);
    const TrackAnalysis chunked = analyseInChunks(song, 777);

    EXPECT_DOUBLE_EQ(whole.bpm, chunked.bpm);
    EXPECT_EQ(whole.openingBeatSeconds, chunked.openingBeatSeconds);
    EXPECT_EQ(whole.closingBeatSeconds, chunked.closingBeatSeconds);
    EXPECT_EQ(whole.openingKey->key, chunked.openingKey->key);
    EXPECT_DOUBLE_EQ(*whole.loudnessLufs, *chunked.loudnessLufs);
}

TEST(TrackAnalyzerTest, SilentTrackHasNoLoudnessTempoOrKey) {
    const std::vector<float> silence(static_cast<std::size_t>(kRate) * 2 * 20, 0.0f);
    const TrackAnalysis a = analyseInChunks(silence, 4096);
    EXPECT_FALSE(a.loudnessLufs.has_value());
    EXPECT_EQ(a.bpm, 0.0);
    EXPECT_FALSE(a.openingBeatSeconds.has_value());
    EXPECT_FALSE(a.closingBeatSeconds.has_value());
    EXPECT_FALSE(a.openingKey.has_value());
    EXPECT_EQ(a.peak, 0.0);
    EXPECT_NEAR(a.durationSeconds, 20.0, 1e-6);
}

TEST(TrackAnalyzerTest, VeryShortTrackIsAnalysedWithoutCrashing) {
    const std::vector<float> blip(2000, 0.1f);  // ~0.05 s of stereo
    const TrackAnalysis a = analyseInChunks(blip, 500);
    EXPECT_EQ(a.bpm, 0.0);
    EXPECT_NEAR(a.durationSeconds, 1000.0 / kRate, 1e-9);
}

TEST(TrackAnalyzerTest, AnalysesAWavFileOnDisk) {
    namespace fs = std::filesystem;
    const auto song = makeSong();
    const fs::path path = fs::temp_directory_path() / "lyric_analyze_test.wav";
    lyric::testing::writeFile(path, lyric::testing::makeWavBytes(song, kRate, 2));

    const auto a = analyzeFile(path.string());
    ASSERT_TRUE(a.has_value());
    EXPECT_NEAR(a->bpm, 120.0, 0.5);
    EXPECT_NEAR(a->durationSeconds, kSeconds, 0.01);
    ASSERT_TRUE(a->openingKey.has_value());
    EXPECT_EQ(a->openingKey->key.name(), "C major");
    fs::remove(path);

    EXPECT_FALSE(analyzeFile("definitely/not/a/real/file.wav").has_value());
}
