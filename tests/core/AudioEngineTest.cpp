#include "Lyric/core/AudioEngine.hpp"
#include "Lyric/core/TrackAnalyzer.hpp"
#include "support/RecordingSink.hpp"
#include "support/SyntheticMusic.hpp"
#include "support/WavWriter.hpp"
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using lyric::core::AudioEngine;
using lyric::core::dbToLinear;
using lyric::core::TransitionMode;
using lyric::core::TransitionOptions;
using lyric::testing::RecordingSink;

namespace {

namespace fs = std::filesystem;

// Writes a mono sine WAV and returns its path.
std::string writeTone(const std::string& name, double frequency, double seconds, int rate = 8000,
                      double amplitude = 0.5) {
    const fs::path path = fs::temp_directory_path() / name;
    lyric::testing::writeFile(
        path, lyric::testing::makeWavBytes(lyric::testing::makeSineSamples(frequency, amplitude, rate, seconds, 1),
                                           rate, 1));
    return path.string();
}

std::string writeDrums(const std::string& name, double bpm, double firstBeat, double seconds, double scale,
                       int rate = 11025) {
    auto drums = lyric::testing::makeDrumTrack(bpm, firstBeat, seconds, rate);
    for (float& s : drums) {
        s *= static_cast<float>(scale);
    }
    const fs::path path = fs::temp_directory_path() / name;
    lyric::testing::writeFile(path, lyric::testing::makeWavBytes(drums, rate, 1));
    return path.string();
}

// Plays everything queued on `engine` to completion (or fails the test after
// `timeoutSeconds`) and returns what came out.
std::vector<float> playToEnd(AudioEngine& engine, RecordingSink& sink, double timeoutSeconds = 60.0) {
    EXPECT_TRUE(engine.start());
    const auto begin = std::chrono::steady_clock::now();
    while (engine.isRunning() &&
           std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() < timeoutSeconds) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT_FALSE(engine.isRunning()) << "engine did not finish in time";
    engine.stop();
    return sink.samples();
}

// Number of times the signal changes sign - for a sine, 2 x frequency x seconds.
int zeroCrossings(const std::vector<float>& samples, std::size_t from, std::size_t to) {
    int count = 0;
    for (std::size_t i = from + 1; i < to; ++i) {
        if ((samples[i - 1] < 0.0f) != (samples[i] < 0.0f)) {
            ++count;
        }
    }
    return count;
}

float peakIn(const std::vector<float>& samples, std::size_t from, std::size_t to) {
    float peak = 0.0f;
    for (std::size_t i = from; i < to && i < samples.size(); ++i) {
        peak = std::max(peak, std::abs(samples[i]));
    }
    return peak;
}

// Thread-safe collector for the engine's transition log.
struct LogCollector {
    std::mutex mutex;
    std::vector<std::string> lines;

    void add(const std::string& line) {
        std::lock_guard<std::mutex> lock(mutex);
        lines.push_back(line);
    }
    bool contains(const std::string& text) {
        std::lock_guard<std::mutex> lock(mutex);
        return std::any_of(lines.begin(), lines.end(),
                           [&](const std::string& l) { return l.find(text) != std::string::npos; });
    }
    // Everything logged, for failure messages.
    std::string all() {
        std::lock_guard<std::mutex> lock(mutex);
        std::string text;
        for (const std::string& l : lines) {
            text += "\n  " + l;
        }
        return text;
    }
};

// Analyses `paths` up front and returns the cache, so the engine's plans are
// available the instant it asks. Without this, the tests would race the
// engine (which plays faster than real time into a recording sink) against
// background analysis, and pass or fail depending on how busy the machine is.
std::shared_ptr<lyric::core::TrackAnalysisCache> prewarmedCache(const std::vector<std::string>& paths) {
    auto cache = std::make_shared<lyric::core::TrackAnalysisCache>();
    for (const std::string& path : paths) {
        cache->request(path);
    }
    for (const std::string& path : paths) {
        cache->waitFor(path, std::chrono::seconds(120));
    }
    return cache;
}

} // namespace

TEST(AudioEngineTest, PlaysASingleTrackToTheEnd) {
    const auto a = writeTone("lyric_eng_single.wav", 440.0, 6.0);
    auto sink = std::make_unique<RecordingSink>();
    RecordingSink& recorded = *sink;
    AudioEngine engine(std::move(sink));
    ASSERT_TRUE(engine.prepare(8000.0, 1));
    engine.enqueue(a);

    const auto out = playToEnd(engine, recorded);
    EXPECT_NEAR(static_cast<double>(out.size()), 48000.0, 4.0);
    EXPECT_NEAR(zeroCrossings(out, 2000, 6000), 440, 4);
    EXPECT_NEAR(peakIn(out, 2000, 6000), 0.5f, 0.02f);
    fs::remove(a);
}

TEST(AudioEngineTest, ThreeTracksAreCrossfadedWithTheRightTotalLengthAtEveryTransition) {
    // Regression test: a track entered through a crossfade had its position
    // counted from zero, so its OWN fade-out started a whole fade-length too
    // late and every transition after the first degraded to a hard cut.
    const auto a = writeTone("lyric_eng_3a.wav", 440.0, 6.0);
    const auto b = writeTone("lyric_eng_3b.wav", 880.0, 6.0);
    const auto c = writeTone("lyric_eng_3c.wav", 1320.0, 6.0);
    auto sink = std::make_unique<RecordingSink>();
    RecordingSink& recorded = *sink;
    AudioEngine engine(std::move(sink));
    ASSERT_TRUE(engine.prepare(8000.0, 1));
    engine.setCrossfadeDuration(1.0);
    engine.enqueue(a);
    engine.enqueue(b);
    engine.enqueue(c);

    const auto out = playToEnd(engine, recorded);

    // 3 tracks x 6 s, minus two 1 s overlaps = 16 s.
    EXPECT_NEAR(static_cast<double>(out.size()), 128000.0, 8.0);

    // Each track is audible, in order, at the right pitch, at its full level.
    EXPECT_NEAR(zeroCrossings(out, 2000, 6000), 440, 4);
    EXPECT_NEAR(zeroCrossings(out, 52000, 56000), 880, 6);
    EXPECT_NEAR(zeroCrossings(out, out.size() - 5000, out.size() - 1000), 1320, 8);
    EXPECT_NEAR(peakIn(out, 52000, 56000), 0.5f, 0.02f);

    // Equal-power blending keeps the level up in the middle of the first fade.
    EXPECT_GT(peakIn(out, 43500, 44500), 0.45f);

    fs::remove(a);
    fs::remove(b);
    fs::remove(c);
}

TEST(AudioEngineTest, FirstTrackStartOffsetSkipsIntoTheTrack) {
    const auto a = writeTone("lyric_eng_off.wav", 440.0, 6.0);
    auto sink = std::make_unique<RecordingSink>();
    RecordingSink& recorded = *sink;
    AudioEngine engine(std::move(sink));
    ASSERT_TRUE(engine.prepare(8000.0, 1));
    engine.setFirstTrackStartOffset(2.0);
    engine.enqueue(a);

    const auto out = playToEnd(engine, recorded);
    EXPECT_NEAR(static_cast<double>(out.size()), 32000.0, 4.0);   // 6 s - 2 s
    fs::remove(a);
}

TEST(AudioEngineTest, StopReturnsPromptlyWhileTracksAreStillPlaying) {
    const auto a = writeTone("lyric_eng_stop_a.wav", 440.0, 6.0);
    const auto b = writeTone("lyric_eng_stop_b.wav", 880.0, 6.0);
    auto sink = std::make_unique<RecordingSink>(8);   // real-time speed: 8 samples per ms at 8 kHz
    AudioEngine engine(std::move(sink));
    ASSERT_TRUE(engine.prepare(8000.0, 1));
    engine.enqueue(a);
    engine.enqueue(b);
    ASSERT_TRUE(engine.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    const auto before = std::chrono::steady_clock::now();
    engine.stop();
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - before).count();
    EXPECT_LT(took, 1.5);
    EXPECT_FALSE(engine.isRunning());

    fs::remove(a);
    fs::remove(b);
}

TEST(AudioEngineTest, AnUnreadableTrackIsSkippedAndPlaybackContinues) {
    const auto a = writeTone("lyric_eng_skip_a.wav", 440.0, 4.0);
    const auto b = writeTone("lyric_eng_skip_b.wav", 880.0, 4.0);
    auto sink = std::make_unique<RecordingSink>();
    RecordingSink& recorded = *sink;
    AudioEngine engine(std::move(sink));
    ASSERT_TRUE(engine.prepare(8000.0, 1));
    engine.setCrossfadeDuration(1.0);
    engine.enqueue(a);
    engine.enqueue("definitely/not/a/real/file.wav");
    engine.enqueue(b);

    const auto out = playToEnd(engine, recorded);
    ASSERT_GT(out.size(), 60000u);
    EXPECT_NEAR(zeroCrossings(out, 1000, 5000), 440, 4);
    EXPECT_NEAR(zeroCrossings(out, out.size() - 5000, out.size() - 1000), 880, 6);
    fs::remove(a);
    fs::remove(b);
}

TEST(AudioEngineTest, SmartModeBeatSyncsMatchingTemposAndEvensOutLoudness) {
    // Same 120 BPM groove, but the second track is half as loud and its
    // first kick lands at a different time.
    const auto a = writeDrums("lyric_eng_smart_a.wav", 120.0, 0.3, 30.0, 1.0);
    const auto b = writeDrums("lyric_eng_smart_b.wav", 120.0, 0.15, 30.0, 0.5);

    TransitionOptions options;   // defaults: target -16 LUFS, beat sync on
    const auto analysisA = lyric::core::analyzeFile(a);
    const auto analysisB = lyric::core::analyzeFile(b);
    ASSERT_TRUE(analysisA.has_value());
    ASSERT_TRUE(analysisB.has_value());
    TransitionOptions planOptions = options;
    planOptions.preferredCrossfadeSeconds = 4.0;
    const auto plan = lyric::core::planTransition(*analysisA, *analysisB, planOptions);
    ASSERT_EQ(plan.curve, lyric::core::CrossfadeCurve::BeatSynchronized);

    auto sink = std::make_unique<RecordingSink>();
    RecordingSink& recorded = *sink;
    AudioEngine engine(std::move(sink));
    ASSERT_TRUE(engine.prepare(11025.0, 1));
    LogCollector log;
    engine.setTransitionLogger([&log](const std::string& line) { log.add(line); });
    engine.setTransitionMode(TransitionMode::Smart);
    engine.setCrossfadeDuration(4.0);
    engine.setAnalysisCache(prewarmedCache({a, b}));
    engine.enqueue(a);
    engine.enqueue(b);

    const auto out = playToEnd(engine, recorded, 120.0);

    EXPECT_TRUE(log.contains("beat-synced")) << "no beat-synced plan was logged. Engine log:" << log.all();

    // Length = everything before the fade + all of B after its entry point.
    const double rate = 11025.0;
    const double trigger = std::round(plan.crossfadeStartSeconds * rate);
    const double expected = trigger - 1.0 + std::round(30.0 * rate) - std::round(plan.incomingStartSeconds * rate);
    EXPECT_NEAR(static_cast<double>(out.size()), expected, 4.0);

    // Loudness matching: each track's solo section is scaled by the gain the
    // planner chose for it, so the output peak ratio follows the input peaks
    // times the gain ratio.
    const double gainA = dbToLinear(lyric::core::trackGainDb(*analysisA, options));
    const double gainB = dbToLinear(lyric::core::trackGainDb(*analysisB, options));
    const float peakA = peakIn(out, static_cast<std::size_t>(2 * rate), static_cast<std::size_t>(6 * rate));
    const float peakB = peakIn(out, out.size() - static_cast<std::size_t>(6 * rate),
                               out.size() - static_cast<std::size_t>(2 * rate));
    const double expectedRatio = (gainB * 0.5) / gainA;   // B's drums are half the level of A's
    ASSERT_GT(peakA, 0.0f);
    EXPECT_NEAR(static_cast<double>(peakB) / static_cast<double>(peakA), expectedRatio, 0.06 * expectedRatio);

    fs::remove(a);
    fs::remove(b);
}

TEST(AudioEngineTest, SmartModeFallsBackToAnEqualPowerFadeWhenTemposDiffer) {
    const auto a = writeDrums("lyric_eng_mis_a.wav", 120.0, 0.3, 30.0, 1.0);
    const auto b = writeDrums("lyric_eng_mis_b.wav", 150.0, 0.3, 30.0, 1.0);

    auto sink = std::make_unique<RecordingSink>();
    RecordingSink& recorded = *sink;
    AudioEngine engine(std::move(sink));
    ASSERT_TRUE(engine.prepare(11025.0, 1));
    LogCollector log;
    engine.setTransitionLogger([&log](const std::string& line) { log.add(line); });
    engine.setTransitionMode(TransitionMode::Smart);
    engine.setCrossfadeDuration(4.0);
    engine.setAnalysisCache(prewarmedCache({a, b}));
    engine.enqueue(a);
    engine.enqueue(b);

    const auto out = playToEnd(engine, recorded, 120.0);

    EXPECT_TRUE(log.contains("equal-power fade")) << "Engine log:" << log.all();
    EXPECT_TRUE(log.contains("differ too much")) << "Engine log:" << log.all();

    // Plain fade that ends with track A: (30 - 4) s of A, then 30 s of B.
    const double rate = 11025.0;
    const double expected = std::round(26.0 * rate) - 1.0 + std::round(30.0 * rate);
    EXPECT_NEAR(static_cast<double>(out.size()), expected, 4.0);

    fs::remove(a);
    fs::remove(b);
}

TEST(AudioEngineTest, SmartModeStillPlaysWhenAnUpcomingTrackCannotBeAnalysed) {
    const auto a = writeDrums("lyric_eng_bad_a.wav", 120.0, 0.3, 20.0, 1.0);
    const auto b = writeTone("lyric_eng_bad_b.wav", 440.0, 6.0, 11025);

    auto sink = std::make_unique<RecordingSink>();
    RecordingSink& recorded = *sink;
    AudioEngine engine(std::move(sink));
    ASSERT_TRUE(engine.prepare(11025.0, 1));
    engine.setTransitionMode(TransitionMode::Smart);
    engine.setCrossfadeDuration(2.0);
    engine.enqueue(a);
    engine.enqueue("definitely/not/a/real/file.wav");
    engine.enqueue(b);

    const auto out = playToEnd(engine, recorded, 120.0);
    EXPECT_GT(out.size(), static_cast<std::size_t>(20 * 11025));   // got through track A at least
    EXPECT_NEAR(zeroCrossings(out, out.size() - 20000, out.size() - 4000),
                static_cast<int>(2.0 * 440.0 * 16000.0 / 11025.0), 12);   // and ended on track B's 440 Hz tone

    fs::remove(a);
    fs::remove(b);
}
