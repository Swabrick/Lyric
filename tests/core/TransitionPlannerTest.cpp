#include "Lyric/core/TransitionPlanner.hpp"
#include <gtest/gtest.h>

#include <cmath>

using lyric::core::CrossfadeCurve;
using lyric::core::KeyEstimate;
using lyric::core::MusicalKey;
using lyric::core::planTransition;
using lyric::core::TrackAnalysis;
using lyric::core::trackGainDb;
using lyric::core::TransitionOptions;
using lyric::core::TransitionPlan;

namespace {

// A 4-minute track with a steady beat. `firstBeat`/`lastBeat` are where the
// beat grid sits at the start and end.
TrackAnalysis makeTrack(double bpm, double firstBeat, double durationSeconds, double lufs = -16.0) {
    TrackAnalysis t;
    t.durationSeconds = durationSeconds;
    t.loudnessLufs = lufs;
    t.peak = 0.5;
    t.bpm = bpm;
    t.bpmConfidence = 0.9;
    t.beatPeriodSeconds = 60.0 / bpm;
    t.openingBeatSeconds = firstBeat;
    // Last beat on the grid at or before the end.
    const double period = 60.0 / bpm;
    t.closingBeatSeconds = firstBeat + std::floor((durationSeconds - firstBeat) / period) * period;
    return t;
}

void setKeys(TrackAnalysis& t, MusicalKey opening, MusicalKey closing, double confidence = 0.8) {
    t.openingKey = KeyEstimate{opening, confidence};
    t.closingKey = KeyEstimate{closing, confidence};
}

// How many beats from `reference` to `time` (should be a whole number).
double beatsBetween(double time, double reference, double period) {
    return (time - reference) / period;
}

bool isWhole(double x) {
    return std::abs(x - std::round(x)) < 1e-6;
}

} // namespace

TEST(TransitionPlannerTest, MatchedTemposGetABeatSynchronisedFade) {
    const TrackAnalysis out = makeTrack(120.0, 0.4, 240.0);
    const TrackAnalysis in = makeTrack(122.0, 0.25, 200.0);   // within 6%
    const TransitionPlan plan = planTransition(out, in);

    EXPECT_EQ(plan.curve, CrossfadeCurve::BeatSynchronized);
    EXPECT_TRUE(plan.tempoMatched);

    // 4 s preferred at 0.5 s/beat = 8 beats = 2 bars.
    EXPECT_NEAR(plan.crossfadeSeconds, 4.0, 1e-9);

    // The fade starts exactly on one of the outgoing track's beats...
    EXPECT_TRUE(isWhole(beatsBetween(plan.crossfadeStartSeconds, *out.closingBeatSeconds, 0.5)));
    // ...and is finished by the end of the track, but not by much more than a beat early.
    EXPECT_LE(plan.crossfadeStartSeconds + plan.crossfadeSeconds, out.durationSeconds + 1e-9);
    EXPECT_GT(plan.crossfadeStartSeconds + plan.crossfadeSeconds, out.durationSeconds - 0.5 - 1e-9);

    // The incoming track enters on its own first beat.
    EXPECT_DOUBLE_EQ(plan.incomingStartSeconds, 0.25);
}

TEST(TransitionPlannerTest, FadeLengthIsAWholeNumberOfBeatsAtAnyTempo) {
    for (double bpm : {70.0, 90.0, 128.0, 174.0}) {
        const TrackAnalysis out = makeTrack(bpm, 0.2, 200.0);
        const TrackAnalysis in = makeTrack(bpm, 0.1, 200.0);
        const TransitionPlan plan = planTransition(out, in);
        ASSERT_EQ(plan.curve, CrossfadeCurve::BeatSynchronized) << bpm;
        EXPECT_TRUE(isWhole(plan.crossfadeSeconds / (60.0 / bpm))) << bpm;
        EXPECT_NEAR(plan.crossfadeSeconds, 4.0, 60.0 / bpm * 2.0) << bpm;  // near the 4 s preference
    }
}

TEST(TransitionPlannerTest, DifferentTemposFallBackToEqualPower) {
    const TrackAnalysis out = makeTrack(120.0, 0.4, 240.0);
    const TrackAnalysis in = makeTrack(150.0, 0.3, 240.0);
    const TransitionPlan plan = planTransition(out, in);

    EXPECT_EQ(plan.curve, CrossfadeCurve::EqualPower);
    EXPECT_FALSE(plan.tempoMatched);
    EXPECT_DOUBLE_EQ(plan.crossfadeSeconds, 4.0);
    EXPECT_DOUBLE_EQ(plan.crossfadeStartSeconds, 236.0);   // ends exactly with the track
    EXPECT_DOUBLE_EQ(plan.incomingStartSeconds, 0.0);
    EXPECT_NE(plan.summary.find("differ"), std::string::npos) << plan.summary;
}

TEST(TransitionPlannerTest, HalfAndDoubleTimeCountAsMatchedTempo) {
    const TrackAnalysis out = makeTrack(70.0, 0.4, 240.0);
    const TrackAnalysis in = makeTrack(140.0, 0.1, 240.0);
    EXPECT_TRUE(planTransition(out, in).tempoMatched);
}

TEST(TransitionPlannerTest, UnsteadyOrUnknownTempoDisablesBeatSync) {
    TrackAnalysis out = makeTrack(120.0, 0.4, 240.0);
    TrackAnalysis in = makeTrack(120.0, 0.4, 240.0);

    in.bpmConfidence = 0.1;
    EXPECT_EQ(planTransition(out, in).curve, CrossfadeCurve::EqualPower);

    in = makeTrack(120.0, 0.4, 240.0);
    in.bpm = 0.0;
    in.openingBeatSeconds.reset();
    EXPECT_EQ(planTransition(out, in).curve, CrossfadeCurve::EqualPower);

    TransitionOptions off;
    off.beatSync = false;
    EXPECT_EQ(planTransition(out, makeTrack(120.0, 0.4, 240.0), off).curve, CrossfadeCurve::EqualPower);
}

TEST(TransitionPlannerTest, ClashingKeysShortenTheFade) {
    TrackAnalysis out = makeTrack(150.0, 0.4, 240.0);   // tempos differ -> plain equal power
    TrackAnalysis in = makeTrack(100.0, 0.4, 240.0);

    setKeys(out, {0, false}, {0, false});                // ends in C major
    setKeys(in, {0, true}, {0, true});                   // C minor opening: 8B vs 5A clash
    const TransitionPlan clash = planTransition(out, in);
    ASSERT_TRUE(clash.keysCompatible.has_value());
    EXPECT_FALSE(*clash.keysCompatible);
    EXPECT_DOUBLE_EQ(clash.crossfadeSeconds, 2.0);       // halved from 4 s

    setKeys(in, {9, true}, {9, true});                   // A minor opening: 8B vs 8A, compatible
    const TransitionPlan fine = planTransition(out, in);
    ASSERT_TRUE(fine.keysCompatible.has_value());
    EXPECT_TRUE(*fine.keysCompatible);
    EXPECT_DOUBLE_EQ(fine.crossfadeSeconds, 4.0);
}

TEST(TransitionPlannerTest, UnsureKeysAreIgnored) {
    TrackAnalysis out = makeTrack(150.0, 0.4, 240.0);
    TrackAnalysis in = makeTrack(100.0, 0.4, 240.0);
    setKeys(out, {0, false}, {0, false}, 0.05);   // below the confidence floor
    setKeys(in, {0, true}, {0, true}, 0.05);
    const TransitionPlan plan = planTransition(out, in);
    EXPECT_FALSE(plan.keysCompatible.has_value());
    EXPECT_DOUBLE_EQ(plan.crossfadeSeconds, 4.0);
}

TEST(TransitionPlannerTest, LoudnessIsMatchedToTheTarget) {
    TrackAnalysis quiet = makeTrack(120.0, 0.4, 240.0, -22.0);
    quiet.peak = 0.1;   // plenty of headroom, so the full +6 dB is allowed
    const TrackAnalysis loud = makeTrack(120.0, 0.4, 240.0, -10.0);
    const TransitionPlan plan = planTransition(quiet, loud);
    EXPECT_NEAR(plan.outgoingGainDb, 6.0, 1e-9);     // -22 -> -16
    EXPECT_NEAR(plan.incomingGainDb, -6.0, 1e-9);    // -10 -> -16

    TransitionOptions off;
    off.matchLoudness = false;
    const TransitionPlan unchanged = planTransition(quiet, loud, off);
    EXPECT_EQ(unchanged.outgoingGainDb, 0.0);
    EXPECT_EQ(unchanged.incomingGainDb, 0.0);
}

TEST(TransitionPlannerTest, BoostIsLimitedSoPeaksDoNotClip) {
    TrackAnalysis t = makeTrack(120.0, 0.4, 240.0, -26.0);   // wants +10 dB
    t.peak = 0.9;                                            // but peaks are already near full scale
    const double headroomDb = 20.0 * std::log10(0.98 / 0.9);
    EXPECT_NEAR(trackGainDb(t), headroomDb, 1e-9);

    t.peak = 0.05;                                           // plenty of room
    EXPECT_NEAR(trackGainDb(t), 10.0, 1e-9);

    // Cuts are never limited by peaks.
    TrackAnalysis hot = makeTrack(120.0, 0.4, 240.0, -6.0);
    hot.peak = 1.0;
    EXPECT_NEAR(trackGainDb(hot), -10.0, 1e-9);
}

TEST(TransitionPlannerTest, UnknownLoudnessMeansNoGainChange) {
    TrackAnalysis silent = makeTrack(120.0, 0.4, 240.0);
    silent.loudnessLufs.reset();
    EXPECT_EQ(trackGainDb(silent), 0.0);
}

TEST(TransitionPlannerTest, GainsAreClampedToSaneLimits) {
    TrackAnalysis veryQuiet = makeTrack(120.0, 0.4, 240.0, -60.0);
    veryQuiet.peak = 0.001;
    EXPECT_NEAR(trackGainDb(veryQuiet), 12.0, 1e-9);   // max boost

    TrackAnalysis veryLoud = makeTrack(120.0, 0.4, 240.0, 10.0);
    EXPECT_NEAR(trackGainDb(veryLoud), -24.0, 1e-9);   // max cut
}

TEST(TransitionPlannerTest, FadeNeverExceedsHalfOfAShortTrack) {
    const TrackAnalysis out = makeTrack(150.0, 0.4, 240.0);
    const TrackAnalysis shortIn = makeTrack(100.0, 0.4, 5.0);   // 5 s long
    const TransitionPlan plan = planTransition(out, shortIn);
    EXPECT_LE(plan.crossfadeSeconds, 2.5 + 1e-9);
    EXPECT_GE(plan.crossfadeSeconds, 1.0);
}

TEST(TransitionPlannerTest, TracksWithUnknownDurationStillGetAPlan) {
    TrackAnalysis out = makeTrack(150.0, 0.4, 0.0);
    out.durationSeconds = 0.0;
    const TrackAnalysis in = makeTrack(100.0, 0.4, 0.0);
    const TransitionPlan plan = planTransition(out, in);
    EXPECT_GE(plan.crossfadeStartSeconds, 0.0);
    EXPECT_GT(plan.crossfadeSeconds, 0.0);
}

TEST(TransitionPlannerTest, SummaryExplainsTheDecision) {
    TrackAnalysis out = makeTrack(120.0, 0.4, 240.0);
    TrackAnalysis in = makeTrack(120.0, 0.4, 240.0);
    setKeys(out, {0, false}, {0, false});
    setKeys(in, {7, false}, {7, false});
    const TransitionPlan plan = planTransition(out, in);
    EXPECT_NE(plan.summary.find("8B -> 9B"), std::string::npos) << plan.summary;
    EXPECT_NE(plan.summary.find("beat-synced"), std::string::npos) << plan.summary;
}
