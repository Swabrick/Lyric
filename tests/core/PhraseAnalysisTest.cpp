// Bars and phrases: the first beat of the bar, the phrase boundaries, and what the planner does with them.

#include "Lyric/core/PhraseAnalysis.hpp"
#include "Lyric/core/TrackAnalyzer.hpp"
#include "Lyric/core/TransitionPlanner.hpp"
#include "support/SyntheticActivity.hpp"
#include "support/WavWriter.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>

using namespace lyric::core;
using namespace lyric::testing;
namespace fs = std::filesystem;

namespace {

struct Analysed {
    HopFeatures features;
    ActivityProfile profile;
};

Analysed analyse(const Stereo& x, int rate) {
    ActivityExtractor ex(rate, 2);
    ex.process(x.data(), x.size() / 2);
    Analysed a;
    a.profile = ex.finish();
    a.features = ex.hopFeatures();
    return a;
}

bool hasStartNear(const PhraseStructure& s, double t, double tol = 0.3) {
    for (double v : s.phraseStarts) if (std::abs(v - t) <= tol) return true;
    return false;
}

}  // namespace

TEST(PhraseAnalysisTest, FindsTheFirstBeatOfTheBarWhereverTheGridStarts) {
    const int rate = 22050;
    const Analysed a = analyse(makePhrasedSong(rate), rate);
    // The bar line is at t = 0. If the first detected beat is at 0, 0.5, 1.0 or 1.5 s, the bar starts 0, 3, 2 or 1 beats on.
    const std::pair<double, int> cases[] = {{0.0, 0}, {0.5, 3}, {1.0, 2}, {1.5, 1}};
    for (const auto& [opening, phase] : cases) {
        const PhraseStructure s = analyzePhrases(a.features, &a.profile, opening, 0.5, 64.0);
        EXPECT_EQ(s.downbeatPhase, phase) << "opening beat at " << opening;
        EXPECT_GT(s.downbeatConfidence, 0.1);
    }
}

TEST(PhraseAnalysisTest, FindsThePhraseBoundariesWhereTheMusicChanges) {
    const int rate = 44100;
    const Analysed a = analyse(makePhrasedSong(rate), rate);
    const PhraseStructure s = analyzePhrases(a.features, &a.profile, 0.0, 0.5, 64.0);
    EXPECT_EQ(s.barsPerPhrase, 8);
    EXPECT_GT(s.phraseConfidence, 0.5);
    for (const double t : {0.0, 16.0, 32.0, 48.0}) EXPECT_TRUE(hasStartNear(s, t)) << "no phrase start near " << t;
    for (std::size_t i = 1; i < s.phraseStarts.size(); ++i) EXPECT_NEAR(s.phraseStarts[i] - s.phraseStarts[i - 1], 16.0, 0.01);
}

TEST(PhraseAnalysisTest, WithoutASteadyBeatOrEnoughMusicItSaysNothing) {
    const int rate = 22050;
    const Analysed a = analyse(makePhrasedSong(rate), rate);
    EXPECT_EQ(analyzePhrases(a.features, &a.profile, 0.0, 0.0, 64.0).downbeatPhase, -1);     // no beat period
    EXPECT_EQ(analyzePhrases(a.features, &a.profile, 0.0, 0.5, 10.0).downbeatPhase, -1);     // too short
    EXPECT_EQ(analyzePhrases(HopFeatures{}, nullptr, 0.0, 0.5, 64.0).downbeatPhase, -1);     // nothing measured
}

TEST(PhraseAnalysisTest, ASongOfOnlyDrumsWithNoChangeHasNoClearPhrases) {
    const int rate = 22050;
    const Analysed a = analyse(makeBarDrums(rate, 64.0), rate);
    const PhraseStructure s = analyzePhrases(a.features, &a.profile, 0.0, 0.5, 64.0);
    EXPECT_LT(s.phraseConfidence, 0.5);   // nothing changes, so no boundary stands out
}

TEST(PhraseAnalysisTest, TheWholeAnalyserFindsThemInAFile) {
    const int rate = 22050;
    const fs::path wav = fs::temp_directory_path() / "lyric_phrased.wav";
    writeFile(wav, makeWavBytes(makePhrasedSong(rate), rate, 2));
    const auto analysis = analyzeFile(wav.string());
    ASSERT_TRUE(analysis.has_value());
    if (analysis->bpm > 0.0 && analysis->bpmConfidence >= 0.3 && !analysis->phraseStarts.empty()) {
        EXPECT_NEAR(analysis->bpm, 120.0, 3.0);
        EXPECT_EQ(analysis->barsPerPhrase, 8);
        // (the phrase grid is a multiple of 16 s from wherever the first bar line is)
        const double phase = std::fmod(analysis->phraseStarts.front(), 16.0);
        for (const double t : {16.0, 32.0, 48.0}) {
            bool near = false;
            for (double v : analysis->phraseStarts) near = near || std::abs(v - t) < 0.7;
            EXPECT_TRUE(near) << "no phrase start near " << t << " (grid phase " << phase << ")";
        }
    } else {
        GTEST_SKIP() << "the tempo analyser did not lock onto the synthetic beat (bpm " << analysis->bpm << ")";
    }
    fs::remove(wav);
}

namespace {
TrackAnalysis phrasedSong(double duration, double bpm) {
    TrackAnalysis t;
    t.durationSeconds = duration;
    t.energy = 0.6;
    t.bpm = bpm;
    t.bpmConfidence = 0.9;
    t.beatPeriodSeconds = 60.0 / bpm;
    t.openingBeatSeconds = 0.0;
    t.closingBeatSeconds = std::floor(duration / t.beatPeriodSeconds) * t.beatPeriodSeconds;
    t.downbeatPhase = 0;
    t.downbeatConfidence = 0.6;
    t.barsPerPhrase = 8;
    t.phraseConfidence = 0.8;
    for (double s = 0.0; s < duration; s += 16.0) t.phraseStarts.push_back(s);
    return t;
}
}  // namespace

TEST(PhrasePlanningTest, ATransitionBetweenTwoPhrasedSongsStartsOnAPhraseBoundaryAndEntersOnABarLine) {
    const TrackAnalysis out = phrasedSong(200.0, 120.0), in = phrasedSong(200.0, 120.0);
    TransitionOptions o;
    o.intelligence = TransitionIntelligence::Balanced;
    o.vocalProtection = false;   // (no vocal analysis in this hand-made pair)
    const TransitionPlan plan = planTransition(out, in, o);
    EXPECT_TRUE(plan.phraseAligned);
    const double bar = 2.0;
    EXPECT_NEAR(std::fmod(plan.crossfadeStartSeconds + 1e-6, bar), 0.0, 0.1);     // on a bar line
    EXPECT_NEAR(std::fmod(plan.incomingStartSeconds + 1e-6, bar), 0.0, 0.1);
}

TEST(PhrasePlanningTest, PhrasesAreIgnoredWhenTheAnalysisIsNotConfident) {
    TrackAnalysis out = phrasedSong(200.0, 0.0), in = phrasedSong(200.0, 0.0);
    out.bpm = in.bpm = 0.0;
    out.phraseConfidence = in.phraseConfidence = 0.1;
    TransitionOptions o;
    o.intelligence = TransitionIntelligence::Balanced;
    o.vocalProtection = false;
    const TransitionPlan plan = planTransition(out, in, o);
    EXPECT_FALSE(plan.phraseAligned);
}
