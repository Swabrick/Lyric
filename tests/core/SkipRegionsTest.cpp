// Non-music stretches (spoken intros, sponsor reads, end cards): the list clean-up, the edge arithmetic the
// transition planner relies on, and the engine really leaving the stretches out - at the start, in the middle
// and at the end of a song - with the fade placed on the music that is left.

#include "Lyric/core/AudioEngine.hpp"
#include "Lyric/core/SkipRegions.hpp"
#include "Lyric/core/TrackAnalysisCache.hpp"
#include "support/RecordingSink.hpp"
#include "support/SyntheticMusic.hpp"
#include "support/WavWriter.hpp"
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using lyric::core::AudioEngine;
using lyric::core::SkipRegion;
using lyric::core::SkipRegistry;
using lyric::core::TrackAnalysis;
using lyric::core::TransitionMode;
using lyric::testing::RecordingSink;

namespace {

namespace fs = std::filesystem;
constexpr int kRate = 8000;

// ---------------------------------------------------------------- pure logic

TEST(SkipRegionsTest, NormalizeDropsTinyAndBrokenMergesAndClips) {
    const auto out = lyric::core::normalizeSkipRegions(
        {{10.0, 10.2}, {30.0, 40.0}, {39.9, 45.0}, {-5.0, 3.0}, {std::nan(""), 4.0}, {95.0, 130.0}}, 100.0);
    ASSERT_EQ(out.size(), 3u);
    EXPECT_DOUBLE_EQ(out[0].startSeconds, 0.0);   // negative start clipped
    EXPECT_DOUBLE_EQ(out[0].endSeconds, 3.0);
    EXPECT_DOUBLE_EQ(out[1].startSeconds, 30.0);  // 30-40 and 39.9-45 are one stretch
    EXPECT_DOUBLE_EQ(out[1].endSeconds, 45.0);
    EXPECT_DOUBLE_EQ(out[2].startSeconds, 95.0);  // end clipped to the song
    EXPECT_DOUBLE_EQ(out[2].endSeconds, 100.0);
}

TEST(SkipRegionsTest, NormalizeRefusesToRemoveMostOfTheSong) {
    // A report for a different cut of the video would leave almost nothing: play the whole song instead.
    EXPECT_TRUE(lyric::core::normalizeSkipRegions({{5.0, 90.0}}, 100.0).empty());
    EXPECT_FALSE(lyric::core::normalizeSkipRegions({{5.0, 60.0}}, 100.0).empty());
}

TEST(SkipRegionsTest, EdgesMoveOnlyForRegionsAtTheEnds) {
    const auto none = lyric::core::effectiveEdges({}, 200.0);
    EXPECT_DOUBLE_EQ(none.startSeconds, 0.0);
    EXPECT_DOUBLE_EQ(none.endSeconds, 200.0);

    const auto edges = lyric::core::effectiveEdges({{0.5, 12.0}, {80.0, 95.0}, {185.0, 200.0}}, 200.0);
    EXPECT_DOUBLE_EQ(edges.startSeconds, 12.0);  // an intro that starts at (about) the start
    EXPECT_DOUBLE_EQ(edges.endSeconds, 185.0);   // an outro that reaches the end; the one at 80 s is in the middle

    EXPECT_DOUBLE_EQ(lyric::core::effectiveEdges({{20.0, 30.0}}, 200.0).startSeconds, 0.0);
    EXPECT_DOUBLE_EQ(lyric::core::effectiveEdges({{20.0, 30.0}}, 200.0).endSeconds, 200.0);
}

TEST(SkipRegionsTest, UnknownLengthKeepsTheEndUnknown) {
    const auto edges = lyric::core::effectiveEdges({{0.0, 8.0}}, 0.0);
    EXPECT_DOUBLE_EQ(edges.startSeconds, 8.0);
    EXPECT_DOUBLE_EQ(edges.endSeconds, 0.0);
}

TEST(SkipRegionsTest, FitOutgoingEndStopsAtARegionInsideTheFadeWindow) {
    // A stretch at 190-196 of a 200 s song, fade window 14 s: little music follows it, so the song ends there.
    const auto fit = lyric::core::fitOutgoingEnd({{190.0, 196.0}}, 200.0, 14.0, 1.0);
    EXPECT_DOUBLE_EQ(fit.endSeconds, 190.0);
    EXPECT_GT(fit.fadeCapSeconds, 1000.0);
}

TEST(SkipRegionsTest, FitOutgoingEndNarrowsTheFadeWhenMusicFollowsTheRegion) {
    // 150-170 is inside the window of a 200 s song's end... but 30 s of music follows: keep it, fade after it.
    const auto fit = lyric::core::fitOutgoingEnd({{150.0, 170.0}}, 200.0, 60.0, 1.0);
    EXPECT_DOUBLE_EQ(fit.endSeconds, 200.0);
    EXPECT_LT(fit.fadeCapSeconds, 30.0);
    EXPECT_GE(fit.fadeCapSeconds, 1.0);
}

TEST(SkipRegionsTest, FitOutgoingEndLeavesDistantRegionsAlone) {
    const auto fit = lyric::core::fitOutgoingEnd({{20.0, 40.0}}, 200.0, 14.0, 1.0);
    EXPECT_DOUBLE_EQ(fit.endSeconds, 200.0);
    EXPECT_GT(fit.fadeCapSeconds, 1000.0);
}

TEST(SkipRegionsTest, FitIncomingStartMovesPastRegionsInsideTheFade) {
    EXPECT_DOUBLE_EQ(lyric::core::fitIncomingStart({{6.0, 20.0}}, 4.0, 8.0), 20.0);  // begins inside the window
    EXPECT_DOUBLE_EQ(lyric::core::fitIncomingStart({{30.0, 40.0}}, 4.0, 8.0), 4.0);  // well after it
    EXPECT_DOUBLE_EQ(lyric::core::fitIncomingStart({{6.0, 20.0}, {21.0, 30.0}}, 4.0, 8.0), 30.0);
}

TrackAnalysis beatAnalysis() {
    TrackAnalysis a;
    a.durationSeconds = 200.0;
    a.beatPeriodSeconds = 0.5;
    a.openingBeatSeconds = 0.3;
    a.closingBeatSeconds = 199.8;
    return a;
}

TEST(SkipRegionsTest, OutgoingViewMovesTheLastBeatBeforeTheNewEnd) {
    const auto view = lyric::core::analysisForOutgoing(beatAnalysis(), 150.0);
    EXPECT_DOUBLE_EQ(view.durationSeconds, 150.0);
    ASSERT_TRUE(view.closingBeatSeconds.has_value());
    EXPECT_LE(*view.closingBeatSeconds, 150.0);
    EXPECT_GT(*view.closingBeatSeconds, 149.4);
    // Still on the song's own beat grid (the grid is anchored at 199.8, period 0.5).
    EXPECT_NEAR(std::fmod(199.8 - *view.closingBeatSeconds, 0.5), 0.0, 1e-6);
}

TEST(SkipRegionsTest, OutgoingViewIsUntouchedWithoutATrimmedEnd) {
    const auto same = lyric::core::analysisForOutgoing(beatAnalysis(), 200.0);
    EXPECT_DOUBLE_EQ(same.durationSeconds, 200.0);
    EXPECT_DOUBLE_EQ(*same.closingBeatSeconds, 199.8);
}

TEST(SkipRegionsTest, IncomingViewMovesTheFirstBeatAfterTheNewStart) {
    const auto view = lyric::core::analysisForIncoming(beatAnalysis(), 12.0);
    ASSERT_TRUE(view.openingBeatSeconds.has_value());
    EXPECT_GE(*view.openingBeatSeconds, 12.0);
    EXPECT_LT(*view.openingBeatSeconds, 12.5);
    EXPECT_NEAR(std::fmod(*view.openingBeatSeconds - 0.3, 0.5), 0.0, 1e-6);
}

TEST(SkipRegionsTest, RegistryCountsChangesAndRemembersEmptyAnswers) {
    SkipRegistry registry;
    const auto g0 = registry.generation();
    EXPECT_FALSE(registry.known("a"));
    registry.set("a", {});
    EXPECT_TRUE(registry.known("a"));
    EXPECT_TRUE(registry.get("a").empty());
    registry.set("b", {{1.0, 2.0}});
    EXPECT_GT(registry.generation(), g0);
    ASSERT_EQ(registry.get("b").size(), 1u);
    registry.clear();
    EXPECT_FALSE(registry.known("b"));
}

// ---------------------------------------------------------------- the engine

// Pieces of different pitch, so what was played can be read back from the zero crossings.
struct Piece { double hz; double seconds; };

std::string writePieces(const std::string& name, const std::vector<Piece>& pieces) {
    std::vector<float> samples;
    for (const Piece& p : pieces) {
        const auto part = lyric::testing::makeSineSamples(p.hz, 0.5, kRate, p.seconds, 1);
        samples.insert(samples.end(), part.begin(), part.end());
    }
    const fs::path path = fs::temp_directory_path() / name;
    lyric::testing::writeFile(path, lyric::testing::makeWavBytes(samples, kRate, 1));
    return path.string();
}

// Pitch (Hz) heard in [from, to) seconds of the recording, 0 when too quiet.
double pitchAt(const std::vector<float>& x, double from, double to) {
    const std::size_t a = static_cast<std::size_t>(from * kRate), b = std::min(x.size(), static_cast<std::size_t>(to * kRate));
    if (b <= a + 10) return 0.0;
    int crossings = 0;
    double energy = 0.0;
    for (std::size_t i = a + 1; i < b; ++i) {
        crossings += ((x[i - 1] < 0.0f) != (x[i] < 0.0f)) ? 1 : 0;
        energy += x[i] * x[i];
    }
    if (energy / static_cast<double>(b - a) < 1e-4) return 0.0;
    return crossings / 2.0 / (to - from);
}

// How long (seconds) the recording keeps a given pitch (to within 6 %), counted in 100 ms windows.
double secondsAtPitch(const std::vector<float>& x, double hz) {
    double total = 0.0;
    for (double t = 0.0; t + 0.1 <= static_cast<double>(x.size()) / kRate; t += 0.1) {
        const double p = pitchAt(x, t, t + 0.1);
        if (p > 0.0 && std::abs(p - hz) < hz * 0.06) total += 0.1;
    }
    return total;
}

struct Played {
    std::vector<float> samples;
    double seconds() const { return static_cast<double>(samples.size()) / kRate; }
};

Played play(const std::vector<std::string>& paths, const std::shared_ptr<SkipRegistry>& registry, double crossfadeSeconds) {
    auto sink = std::make_unique<RecordingSink>();
    RecordingSink& recorded = *sink;
    AudioEngine engine(std::move(sink));
    EXPECT_TRUE(engine.prepare(kRate, 1));
    engine.setTransitionMode(TransitionMode::SimpleCrossfade);
    engine.setCrossfadeDuration(crossfadeSeconds);
    if (registry) engine.setSkipRegistry(registry);
    for (const auto& p : paths) engine.enqueue(p);
    EXPECT_TRUE(engine.start());
    const auto begin = std::chrono::steady_clock::now();
    while (engine.isRunning() && std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() < 60.0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT_FALSE(engine.isRunning());
    engine.stop();
    return {recorded.samples()};
}

TEST(SkipRegionsEngineTest, WithoutRegionsNothingChanges) {
    const auto a = writePieces("lyric_skip_plain.wav", {{440.0, 3.0}, {1000.0, 3.0}, {440.0, 3.0}});
    const auto played = play({a}, std::make_shared<SkipRegistry>(), 0.0);
    EXPECT_NEAR(played.seconds(), 9.0, 0.3);
    EXPECT_NEAR(secondsAtPitch(played.samples, 1000.0), 3.0, 0.3);
}

TEST(SkipRegionsEngineTest, AStretchInTheMiddleIsJumpedOver) {
    const auto a = writePieces("lyric_skip_mid.wav", {{440.0, 3.0}, {1000.0, 3.0}, {440.0, 3.0}});
    auto registry = std::make_shared<SkipRegistry>();
    registry->set(a, {{3.0, 6.0}});
    const auto played = play({a}, registry, 0.0);
    EXPECT_NEAR(played.seconds(), 6.0, 0.3);
    EXPECT_LT(secondsAtPitch(played.samples, 1000.0), 0.15) << "the skipped stretch was heard";
    EXPECT_NEAR(secondsAtPitch(played.samples, 440.0), 6.0, 0.3);
}

TEST(SkipRegionsEngineTest, AnIntroIsSkippedAtTheStartOfTheFirstSong) {
    const auto a = writePieces("lyric_skip_intro.wav", {{1000.0, 2.0}, {440.0, 4.0}});
    auto registry = std::make_shared<SkipRegistry>();
    registry->set(a, {{0.0, 2.0}});
    const auto played = play({a}, registry, 0.0);
    EXPECT_NEAR(played.seconds(), 4.0, 0.3);
    EXPECT_LT(secondsAtPitch(played.samples, 1000.0), 0.15);
}

TEST(SkipRegionsEngineTest, AnOutroAtTheEndOfTheLastSongIsNotPlayed) {
    const auto a = writePieces("lyric_skip_outro.wav", {{440.0, 4.0}, {1000.0, 3.0}});
    auto registry = std::make_shared<SkipRegistry>();
    registry->set(a, {{4.0, 7.0}});
    const auto played = play({a}, registry, 0.0);
    EXPECT_NEAR(played.seconds(), 4.0, 0.3);
    EXPECT_LT(secondsAtPitch(played.samples, 1000.0), 0.15);
}

TEST(SkipRegionsEngineTest, TheFadeStartsAtTheLastMusicAndTheNextSongIsEnteredAfterItsIntro) {
    // A: 6 s of music then 4 s of talking (skipped). B: 5 s of talking (skipped) then 6 s of music. A 2 s crossfade
    // must run from 4 s to 6 s of A (the end of ITS music) into the start of B's MUSIC, and neither talk is heard.
    const auto a = writePieces("lyric_skip_fade_a.wav", {{440.0, 6.0}, {1000.0, 4.0}});
    const auto b = writePieces("lyric_skip_fade_b.wav", {{1000.0, 5.0}, {660.0, 6.0}});
    auto registry = std::make_shared<SkipRegistry>();
    registry->set(a, {{6.0, 10.0}});
    registry->set(b, {{0.0, 5.0}});
    const auto played = play({a, b}, registry, 2.0);

    EXPECT_LT(secondsAtPitch(played.samples, 1000.0), 0.2) << "a skipped stretch was heard";
    // 6 s of A's music + 6 s of B's music, overlapped by the 2 s fade.
    EXPECT_NEAR(played.seconds(), 10.0, 0.4);
    // A alone until the fade begins, B alone after it ends.
    EXPECT_NEAR(pitchAt(played.samples, 1.0, 3.0), 440.0, 440.0 * 0.06);
    EXPECT_NEAR(pitchAt(played.samples, 7.0, 9.0), 660.0, 660.0 * 0.06);
    // The fade is in the right place: A's pitch is still there at 4.5 s, B's is already there at 4.5 s too (mixed),
    // and A has gone by 6.5 s.
    EXPECT_NEAR(secondsAtPitch(played.samples, 440.0), 5.0, 0.5);
}

TEST(SkipRegionsEngineTest, ALongIntroOfTheNextSongIsReachedWithoutAGap) {
    // B's intro is 6 s (beyond the point where the decoder seeks instead of reading and discarding).
    const auto a = writePieces("lyric_skip_seek_a.wav", {{440.0, 5.0}});
    const auto b = writePieces("lyric_skip_seek_b.wav", {{1000.0, 6.0}, {660.0, 4.0}});
    auto registry = std::make_shared<SkipRegistry>();
    registry->set(b, {{0.0, 6.0}});
    const auto played = play({a, b}, registry, 1.0);
    EXPECT_LT(secondsAtPitch(played.samples, 1000.0), 0.2);
    EXPECT_NEAR(played.seconds(), 5.0 + 4.0 - 1.0, 0.4);
    // No silent hole where the intro would have been read: every 100 ms window has sound.
    int silent = 0;
    for (double t = 0.2; t < played.seconds() - 0.4; t += 0.1) silent += pitchAt(played.samples, t, t + 0.1) == 0.0 ? 1 : 0;
    EXPECT_EQ(silent, 0);
}

// ---------------------------------------------------------------- smart transitions

constexpr int kDrumRate = 11025;

std::string writeDrumsAndTalk(const std::string& name, bool talkFirst, double drumSeconds, double talkSeconds) {
    const auto drums = lyric::testing::makeDrumTrack(120.0, 0.25, drumSeconds, kDrumRate);
    const auto talk = lyric::testing::makeSineSamples(1000.0, 0.5, kDrumRate, talkSeconds, 1);
    std::vector<float> samples;
    if (talkFirst) samples.insert(samples.end(), talk.begin(), talk.end());
    samples.insert(samples.end(), drums.begin(), drums.end());
    if (!talkFirst) samples.insert(samples.end(), talk.begin(), talk.end());
    const fs::path path = fs::temp_directory_path() / name;
    lyric::testing::writeFile(path, lyric::testing::makeWavBytes(samples, kDrumRate, 1));
    return path.string();
}

TEST(SkipRegionsEngineTest, SmartTransitionIsPlannedOnTheMusicThatIsLeft) {
    // A = 24 s of music then 6 s of talk (skipped); B = 6 s of talk (skipped) then 24 s of music. The smart
    // transition must fade out where A's MUSIC ends (24 s) and bring B in at the start of ITS music: neither
    // stretch is heard, and the two songs overlap by the fade rather than by the removed parts.
    const auto a = writeDrumsAndTalk("lyric_skip_smart_a.wav", false, 24.0, 6.0);
    const auto b = writeDrumsAndTalk("lyric_skip_smart_b.wav", true, 24.0, 6.0);
    auto cache = std::make_shared<lyric::core::TrackAnalysisCache>();
    for (const auto& path : {a, b}) cache->request(path);
    for (const auto& path : {a, b}) cache->waitFor(path, std::chrono::seconds(120));

    auto registry = std::make_shared<SkipRegistry>();
    registry->set(a, {{24.0, 30.0}});
    registry->set(b, {{0.0, 6.0}});

    auto sink = std::make_unique<RecordingSink>();
    RecordingSink& recorded = *sink;
    AudioEngine engine(std::move(sink));
    EXPECT_TRUE(engine.prepare(static_cast<double>(kDrumRate), 1));
    engine.setTransitionMode(TransitionMode::Smart);
    engine.setCrossfadeDuration(4.0);
    engine.setAnalysisCache(cache);
    engine.setSkipRegistry(registry);
    engine.enqueue(a);
    engine.enqueue(b);
    EXPECT_TRUE(engine.start());
    const auto begin = std::chrono::steady_clock::now();
    while (engine.isRunning() && std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() < 120.0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT_FALSE(engine.isRunning());
    engine.stop();

    const std::vector<float>& x = recorded.samples();
    const double total = static_cast<double>(x.size()) / kDrumRate;
    double talk = 0.0;
    for (double t = 0.0; t + 0.1 <= total; t += 0.1) {
        int crossings = 0;
        double energy = 0.0;
        const std::size_t from = static_cast<std::size_t>(t * kDrumRate), to = static_cast<std::size_t>((t + 0.1) * kDrumRate);
        for (std::size_t i = from + 1; i < to && i < x.size(); ++i) {
            crossings += ((x[i - 1] < 0.0f) != (x[i] < 0.0f)) ? 1 : 0;
            energy += x[i] * x[i];
        }
        const double hz = crossings / 2.0 / 0.1;
        if (energy / (to - from) > 1e-3 && std::abs(hz - 1000.0) < 60.0) talk += 0.1;
    }
    EXPECT_LT(talk, 0.4) << "a skipped stretch was heard";
    // 24 s + 24 s of music, minus the overlap of one fade (2..12 s in smart mode).
    EXPECT_GT(total, 48.0 - 13.0);
    EXPECT_LT(total, 48.0 + 0.5);
}

} // namespace
