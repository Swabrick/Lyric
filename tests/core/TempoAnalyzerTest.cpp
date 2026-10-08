#include "Lyric/core/TempoAnalyzer.hpp"
#include "support/SyntheticMusic.hpp"
#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <vector>

using lyric::core::estimateBeatPhase;
using lyric::core::estimateTempo;
using lyric::testing::makeDrumTrack;

namespace {

constexpr double kRate = 11025.0;

// Distance between two phases on a circle of the given period (so 0.01 and
// period-0.01 are 0.02 apart, not period-0.02).
double phaseError(double estimated, double expected, double period) {
    double d = std::fmod(estimated - expected, period);
    if (d > period / 2) d -= period;
    if (d < -period / 2) d += period;
    return std::abs(d);
}

// Tempo detection can legitimately land on half or double the "felt" tempo
// (a 174 BPM drum loop is also a perfectly good 87 BPM one).
bool matchesOrIsOctave(double estimated, double expected, double toleranceBpm) {
    return std::abs(estimated - expected) <= toleranceBpm ||
           std::abs(estimated - expected * 2.0) <= toleranceBpm * 2.0 ||
           std::abs(estimated - expected / 2.0) <= toleranceBpm / 2.0;
}

} // namespace

TEST(TempoAnalyzerTest, FindsTheTempoOfCommonDanceAndPopSpeeds) {
    for (double bpm : {90.0, 100.0, 120.0, 128.0, 140.0}) {
        const auto tempo = estimateTempo(makeDrumTrack(bpm, 0.3, 30.0, kRate), kRate);
        ASSERT_TRUE(tempo.has_value()) << bpm;
        EXPECT_NEAR(tempo->bpm, bpm, 0.5);
        EXPECT_NEAR(tempo->beatPeriodSeconds, 60.0 / bpm, 0.005);
        EXPECT_GT(tempo->confidence, 0.8);
    }
}

TEST(TempoAnalyzerTest, OffBeatHiHatsDoNotConfuseTempoOrBeatPlacement) {
    const double bpm = 120.0;
    const auto tempo = estimateTempo(makeDrumTrack(bpm, 0.3, 30.0, kRate, true), kRate);
    ASSERT_TRUE(tempo.has_value());
    EXPECT_NEAR(tempo->bpm, bpm, 0.5);
    // Beats are placed on the kicks, not on the hats halfway between.
    EXPECT_LT(phaseError(tempo->beatPhaseSeconds, 0.3, 0.5), 0.015);
}

TEST(TempoAnalyzerTest, BeatPhaseLandsOnTheFirstKick) {
    for (double firstBeat : {0.0, 0.17, 0.3, 0.41}) {
        const auto tempo = estimateTempo(makeDrumTrack(128.0, firstBeat, 30.0, kRate), kRate);
        ASSERT_TRUE(tempo.has_value());
        const double period = 60.0 / 128.0;
        EXPECT_GE(tempo->beatPhaseSeconds, 0.0);
        EXPECT_LT(tempo->beatPhaseSeconds, period);
        EXPECT_LT(phaseError(tempo->beatPhaseSeconds, firstBeat, period), 0.015) << firstBeat;
    }
}

TEST(TempoAnalyzerTest, DoubleOrHalfTimeCountsAsTheSameGroove) {
    const auto tempo = estimateTempo(makeDrumTrack(174.0, 0.3, 30.0, kRate), kRate);
    ASSERT_TRUE(tempo.has_value());
    EXPECT_TRUE(matchesOrIsOctave(tempo->bpm, 174.0, 1.0)) << tempo->bpm;
}

TEST(TempoAnalyzerTest, WorksAtOtherSampleRates) {
    const auto tempo = estimateTempo(makeDrumTrack(120.0, 0.3, 30.0, 12000.0), 12000.0);
    ASSERT_TRUE(tempo.has_value());
    EXPECT_NEAR(tempo->bpm, 120.0, 0.5);
}

TEST(TempoAnalyzerTest, SilenceHasNoTempo) {
    const std::vector<float> silence(static_cast<std::size_t>(kRate * 20), 0.0f);
    EXPECT_FALSE(estimateTempo(silence, kRate).has_value());
}

TEST(TempoAnalyzerTest, SteadyToneWithNoDrumsHasNoTempo) {
    std::vector<float> tone(static_cast<std::size_t>(kRate * 20));
    for (std::size_t i = 0; i < tone.size(); ++i) {
        tone[i] = 0.3f * static_cast<float>(std::sin(0.1 * static_cast<double>(i)));
    }
    EXPECT_FALSE(estimateTempo(tone, kRate).has_value());
}

TEST(TempoAnalyzerTest, WhiteNoiseGivesNoConfidentTempo) {
    std::vector<float> noise(static_cast<std::size_t>(kRate * 30));
    std::uint32_t state = 7;
    for (float& x : noise) {
        state = state * 1664525u + 1013904223u;
        x = 0.3f * (static_cast<float>((state >> 16) & 0xFFFF) / 32768.0f - 1.0f);
    }
    const auto tempo = estimateTempo(noise, kRate);
    if (tempo.has_value()) {
        EXPECT_LT(tempo->confidence, 0.2);
    }
}

TEST(TempoAnalyzerTest, TooShortToAnalyse) {
    EXPECT_FALSE(estimateTempo(makeDrumTrack(120.0, 0.1, 2.0, kRate), kRate).has_value());
    EXPECT_FALSE(estimateTempo({}, kRate).has_value());
}

TEST(TempoAnalyzerTest, BeatPhaseOfAKnownPeriodWorksOnTheTailOfALongTrack) {
    // 70 s of 120 BPM with the first kick at 0.3 s. Cut out the last 20 s
    // (starting at t = 50 s); beats there fall at 0.3 + 0.5k, so relative to
    // the cut they sit at (0.3 - 50) mod 0.5 = 0.3 into each beat.
    const auto full = makeDrumTrack(120.0, 0.3, 70.0, kRate);
    const auto cutStart = static_cast<std::size_t>(50.0 * kRate);
    const std::vector<float> tail(full.begin() + static_cast<std::ptrdiff_t>(cutStart), full.end());

    const auto phase = estimateBeatPhase(tail, kRate, 0.5);
    ASSERT_TRUE(phase.has_value());
    EXPECT_LT(phaseError(*phase, 0.3, 0.5), 0.015);
}

TEST(TempoAnalyzerTest, BeatPhaseRejectsBadInput) {
    const auto drums = makeDrumTrack(120.0, 0.3, 20.0, kRate);
    EXPECT_FALSE(estimateBeatPhase(drums, kRate, 0.0).has_value());
    EXPECT_FALSE(estimateBeatPhase(drums, kRate, -1.0).has_value());
    EXPECT_FALSE(estimateBeatPhase(std::vector<float>(static_cast<std::size_t>(kRate * 10), 0.0f), kRate, 0.5)
                     .has_value());
}
