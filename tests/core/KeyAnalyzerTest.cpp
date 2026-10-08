#include "Lyric/core/KeyAnalyzer.hpp"
#include "support/SyntheticMusic.hpp"
#include <gtest/gtest.h>

#include <vector>

using lyric::core::estimateKey;
using lyric::core::harmonicallyCompatible;
using lyric::core::MusicalKey;
using lyric::testing::aMinorProgression;
using lyric::testing::cMajorProgression;
using lyric::testing::makeLoopedProgression;
using lyric::testing::transpose;

namespace {
constexpr double kRate = 11025.0;
}

TEST(KeyAnalyzerTest, RecognisesCMajorAndAMinorProgressions) {
    const auto major = estimateKey(makeLoopedProgression(cMajorProgression(), 2.0, 20.0, kRate), kRate);
    ASSERT_TRUE(major.has_value());
    EXPECT_EQ(major->key.name(), "C major");
    EXPECT_GT(major->confidence, 0.5);

    const auto minor = estimateKey(makeLoopedProgression(aMinorProgression(), 2.0, 20.0, kRate), kRate);
    ASSERT_TRUE(minor.has_value());
    EXPECT_EQ(minor->key.name(), "A minor");
    EXPECT_GT(minor->confidence, 0.5);
}

TEST(KeyAnalyzerTest, TransposingMusicMovesTheKeyByTheSameAmount) {
    for (int shift : {2, 6, -5, 11}) {
        const auto major =
            estimateKey(makeLoopedProgression(transpose(cMajorProgression(), shift), 2.0, 20.0, kRate), kRate);
        ASSERT_TRUE(major.has_value());
        EXPECT_EQ(major->key.tonic, ((shift % 12) + 12) % 12) << shift;
        EXPECT_FALSE(major->key.minor);

        const auto minor =
            estimateKey(makeLoopedProgression(transpose(aMinorProgression(), shift), 2.0, 20.0, kRate), kRate);
        ASSERT_TRUE(minor.has_value());
        EXPECT_EQ(minor->key.tonic, (9 + shift % 12 + 12) % 12) << shift;
        EXPECT_TRUE(minor->key.minor);
    }
}

TEST(KeyAnalyzerTest, SilenceAndTinyClipsHaveNoKey) {
    EXPECT_FALSE(estimateKey(std::vector<float>(static_cast<std::size_t>(kRate * 20), 0.0f), kRate).has_value());
    EXPECT_FALSE(estimateKey(std::vector<float>(1000, 0.1f), kRate).has_value());
    EXPECT_FALSE(estimateKey({}, kRate).has_value());
}

TEST(KeyAnalyzerTest, NamesKeysAndMapsThemOntoTheCamelotWheel) {
    EXPECT_EQ((MusicalKey{0, false}.name()), "C major");
    EXPECT_EQ((MusicalKey{9, true}.name()), "A minor");
    EXPECT_EQ((MusicalKey{6, false}.name()), "F# major");

    EXPECT_EQ((MusicalKey{0, false}.camelot()), "8B");   // C major
    EXPECT_EQ((MusicalKey{9, true}.camelot()), "8A");    // A minor (relative of C major)
    EXPECT_EQ((MusicalKey{7, false}.camelot()), "9B");   // G major
    EXPECT_EQ((MusicalKey{4, true}.camelot()), "9A");    // E minor
    EXPECT_EQ((MusicalKey{5, false}.camelot()), "7B");   // F major
    EXPECT_EQ((MusicalKey{2, true}.camelot()), "7A");    // D minor
    EXPECT_EQ((MusicalKey{6, false}.camelot()), "2B");   // F# major
    EXPECT_EQ((MusicalKey{11, false}.camelot()), "1B");  // B major
}

TEST(KeyAnalyzerTest, HarmonicCompatibilityFollowsTheCamelotRules) {
    const MusicalKey cMajor{0, false};   // 8B
    const MusicalKey aMinor{9, true};    // 8A  - relative minor
    const MusicalKey gMajor{7, false};   // 9B  - a fifth up
    const MusicalKey fMajor{5, false};   // 7B  - a fifth down
    const MusicalKey dMajor{2, false};   // 10B - two fifths up
    const MusicalKey dMinor{2, true};    // 7A

    EXPECT_TRUE(harmonicallyCompatible(cMajor, cMajor));
    EXPECT_TRUE(harmonicallyCompatible(cMajor, aMinor));
    EXPECT_TRUE(harmonicallyCompatible(cMajor, gMajor));
    EXPECT_TRUE(harmonicallyCompatible(gMajor, cMajor));
    EXPECT_TRUE(harmonicallyCompatible(cMajor, fMajor));
    EXPECT_FALSE(harmonicallyCompatible(cMajor, dMajor));
    EXPECT_FALSE(harmonicallyCompatible(cMajor, dMinor));   // 8B vs 7A: both number and letter differ
    EXPECT_TRUE(harmonicallyCompatible(aMinor, dMinor));    // 8A vs 7A

    // The wheel wraps: 12 and 1 are neighbours.
    EXPECT_TRUE(harmonicallyCompatible(MusicalKey{4, false}, MusicalKey{11, false}));  // 12B ~ 1B
}
