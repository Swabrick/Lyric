#include "Lyric/core/Energy.hpp"
#include "Lyric/core/TrackAnalyzer.hpp"
#include "support/SyntheticMusic.hpp"
#include <gtest/gtest.h>

#include <vector>

using lyric::core::computeEnergy;
using lyric::core::TrackAnalyzer;

namespace {

constexpr int kRate = 22050;

lyric::core::TrackAnalysis analyse(const std::vector<float>& mono) {
    TrackAnalyzer analyzer(kRate, 1);
    analyzer.process(mono.data(), mono.size());
    return analyzer.finish();
}

std::vector<float> scaled(std::vector<float> samples, float gain) {
    for (float& s : samples) {
        s *= gain;
    }
    return samples;
}

} // namespace

TEST(EnergyTest, ScoreStaysWithinZeroToTen) {
    EXPECT_GE(computeEnergy(-60.0, 0.0, 0.0, 0.0), 0.0);
    EXPECT_LE(computeEnergy(0.0, 400.0, 5.0, 1000.0), 10.0);
    EXPECT_LE(computeEnergy(-1.0, 200.0, 1.0, 50.0), 10.0);
}

TEST(EnergyTest, SilenceScoresZero) {
    EXPECT_DOUBLE_EQ(computeEnergy(std::nullopt, 120.0, 1.0, 0.9), 0.0);
}

TEST(EnergyTest, IncreasesWithLoudness) {
    const double quiet = computeEnergy(-24.0, 110.0, 0.8, 0.3);
    const double medium = computeEnergy(-14.0, 110.0, 0.8, 0.3);
    const double loud = computeEnergy(-7.0, 110.0, 0.8, 0.3);
    EXPECT_LT(quiet, medium);
    EXPECT_LT(medium, loud);
}

TEST(EnergyTest, IncreasesWithTempoWhenTheTempoIsReliable) {
    EXPECT_LT(computeEnergy(-12.0, 70.0, 0.9, 0.3), computeEnergy(-12.0, 100.0, 0.9, 0.3));
    EXPECT_LT(computeEnergy(-12.0, 100.0, 0.9, 0.3), computeEnergy(-12.0, 150.0, 0.9, 0.3));
}

TEST(EnergyTest, AnUnreliableTempoCountsLessThanAReliableOne) {
    const double reliable = computeEnergy(-12.0, 160.0, 1.0, 0.3);
    const double unreliable = computeEnergy(-12.0, 160.0, 0.1, 0.3);
    EXPECT_LT(unreliable, reliable);
}

TEST(EnergyTest, IncreasesWithSpectralActivity) {
    EXPECT_LT(computeEnergy(-12.0, 100.0, 0.8, 0.1), computeEnergy(-12.0, 100.0, 0.8, 0.4));
    EXPECT_LT(computeEnergy(-12.0, 100.0, 0.8, 0.4), computeEnergy(-12.0, 100.0, 0.8, 1.2));
}

TEST(EnergyTest, ATrackWithNoSteadyBeatStillGetsAScore) {
    const double score = computeEnergy(-14.0, 0.0, 0.0, 0.2);
    EXPECT_GT(score, 0.0);
    EXPECT_LT(score, 10.0);
}

TEST(EnergyTest, NegativeActivityIsTreatedAsZero) {
    EXPECT_DOUBLE_EQ(computeEnergy(-12.0, 100.0, 0.8, -3.0), computeEnergy(-12.0, 100.0, 0.8, 0.0));
}

TEST(EnergyAnalysisTest, BusyLoudDrumsOutscoreAQuietSustainedPad) {
    const auto busy = analyse(lyric::testing::makeDrumTrack(140.0, 0.1, 40.0, kRate, /*offbeatHats=*/true));
    const auto pad = analyse(scaled(
        lyric::testing::makeLoopedProgression(lyric::testing::cMajorProgression(), 4.0, 40.0, kRate), 0.15f));

    EXPECT_GT(busy.energy, pad.energy + 2.0);
    EXPECT_GT(busy.activity, pad.activity);
    EXPECT_GE(pad.energy, 0.0);
    EXPECT_LE(busy.energy, 10.0);
}

TEST(EnergyAnalysisTest, TheSameMusicScoresLowerWhenItIsMuchQuieter) {
    const auto drums = lyric::testing::makeDrumTrack(120.0, 0.1, 40.0, kRate, true);
    const auto loud = analyse(drums);
    const auto quiet = analyse(scaled(drums, 0.05f));  // 26 dB down
    EXPECT_GT(loud.energy, quiet.energy);
}

TEST(EnergyAnalysisTest, SilentAudioHasZeroEnergy) {
    const auto result = analyse(std::vector<float>(kRate * 30, 0.0f));
    EXPECT_DOUBLE_EQ(result.energy, 0.0);
}
