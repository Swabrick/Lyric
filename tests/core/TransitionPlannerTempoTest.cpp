// TransitionPlanner: the speed the incoming song is played at so that its tempo matches the outgoing song's.

#include "Lyric/core/TransitionPlanner.hpp"
#include <gtest/gtest.h>

#include <cmath>

using lyric::core::planTransition;
using lyric::core::TrackAnalysis;
using lyric::core::TransitionOptions;
using lyric::core::TransitionPlan;

namespace {

TrackAnalysis makeTrack(double bpm, double firstBeat, double durationSeconds) {
    TrackAnalysis t;
    t.durationSeconds = durationSeconds;
    t.loudnessLufs = -16.0;
    t.peak = 0.5;
    t.bpm = bpm;
    t.bpmConfidence = 0.9;
    t.beatPeriodSeconds = 60.0 / bpm;
    t.openingBeatSeconds = firstBeat;
    const double period = 60.0 / bpm;
    t.closingBeatSeconds = firstBeat + std::floor((durationSeconds - firstBeat) / period) * period;
    return t;
}

}  // namespace

TEST(TransitionPlannerTempoTest, ASlightlyDifferentTempoIsPlayedAtTheOutgoingSpeed) {
    const auto out = makeTrack(120.0, 0.2, 240.0);
    const auto in = makeTrack(126.0, 0.3, 240.0);  // 5 % faster
    const TransitionPlan plan = planTransition(out, in);
    EXPECT_TRUE(plan.tempoMatched);
    EXPECT_NEAR(plan.incomingRate, 120.0 / 126.0, 1e-9) << "slowed down to 120 BPM";
    EXPECT_NEAR(in.bpm * plan.incomingRate, out.bpm, 1e-9);
}

TEST(TransitionPlannerTempoTest, AFasterOutgoingTrackSpeedsTheIncomingOneUp) {
    const TransitionPlan plan = planTransition(makeTrack(128.0, 0.2, 240.0), makeTrack(124.0, 0.3, 240.0));
    EXPECT_GT(plan.incomingRate, 1.0);
    EXPECT_NEAR(plan.incomingRate, 128.0 / 124.0, 1e-9);
}

TEST(TransitionPlannerTempoTest, HalfAndDoubleTimeKeepTheirOwnSpeedWhenTheGridAlreadyFits) {
    const TransitionPlan plan = planTransition(makeTrack(70.0, 0.2, 240.0), makeTrack(140.0, 0.3, 240.0));
    EXPECT_TRUE(plan.tempoMatched);
    EXPECT_DOUBLE_EQ(plan.incomingRate, 1.0);
    const TransitionPlan near = planTransition(makeTrack(70.0, 0.2, 240.0), makeTrack(147.0, 0.3, 240.0));
    EXPECT_NEAR(near.incomingRate, 140.0 / 147.0, 1e-9) << "a double-time track 5 % off is brought to exactly double";
}

TEST(TransitionPlannerTempoTest, TempoTooFarApartOrTooCloseNeedsNoChange) {
    EXPECT_DOUBLE_EQ(planTransition(makeTrack(120.0, 0.2, 240.0), makeTrack(140.0, 0.3, 240.0)).incomingRate, 1.0);
    EXPECT_DOUBLE_EQ(planTransition(makeTrack(120.0, 0.2, 240.0), makeTrack(120.2, 0.3, 240.0)).incomingRate, 1.0);
}

TEST(TransitionPlannerTempoTest, TempoSyncCanBeSwitchedOff) {
    TransitionOptions options;
    options.tempoSync = false;
    const TransitionPlan plan = planTransition(makeTrack(120.0, 0.2, 240.0), makeTrack(126.0, 0.3, 240.0), options);
    EXPECT_TRUE(plan.tempoMatched);
    EXPECT_DOUBLE_EQ(plan.incomingRate, 1.0);
}
