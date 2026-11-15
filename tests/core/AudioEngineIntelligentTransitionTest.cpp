// The engine end to end with transition intelligence: real (synthetic) songs go through the analyser, the planner
// and the mixer, and the engine reports what it did.

#include "Lyric/core/AudioEngine.hpp"
#include "Lyric/core/TrackAnalysisCache.hpp"
#include "support/RecordingSink.hpp"
#include "support/SyntheticActivity.hpp"
#include "support/WavWriter.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>

using namespace lyric::core;
using lyric::testing::RecordingSink;
namespace fs = std::filesystem;

namespace {

constexpr int kRate = 22050;

std::string writeSong(const std::string& name, const lyric::testing::Stereo& x) {
    const fs::path path = fs::temp_directory_path() / name;
    lyric::testing::writeFile(path, lyric::testing::makeWavBytes(x, kRate, 2));
    return path.string();
}

struct Outcome {
    TransitionReport report;
    std::size_t frames = 0;
};

Outcome play(const std::string& a, const std::string& b, TransitionIntelligence intelligence) {
    auto cache = std::make_shared<TrackAnalysisCache>();
    for (const auto& p : {a, b}) cache->request(p);
    for (const auto& p : {a, b}) cache->waitFor(p, std::chrono::seconds(120));

    auto sink = std::make_unique<RecordingSink>();
    RecordingSink& recorded = *sink;
    AudioEngine engine(std::move(sink));
    EXPECT_TRUE(engine.prepare(kRate, 2));
    engine.setTransitionMode(TransitionMode::Smart);
    engine.setCrossfadeDuration(4.0);
    TransitionOptions options;
    options.intelligence = intelligence;
    options.matchLoudness = false;
    options.beatSync = false;
    options.maxCrossfadeSeconds = 8.0;
    engine.setTransitionOptions(options);
    engine.setAnalysisCache(cache);
    engine.enqueue(a);
    engine.enqueue(b);
    EXPECT_TRUE(engine.start());
    const auto begin = std::chrono::steady_clock::now();
    while (engine.isRunning() && std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() < 120.0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT_FALSE(engine.isRunning());
    Outcome out;
    out.report = engine.lastTransition();
    out.frames = recorded.samples().size() / 2;
    engine.stop();
    return out;
}

}  // namespace

TEST(AudioEngineIntelligentTransitionTest, AVocalEndingIntoAnInstrumentalIntroIsHandedOffWithoutAVocalCollision) {
    using namespace lyric::testing;
    Stereo a = makeVoice(kRate, 18.0);
    append(a, makeWidePad(kRate, 12.0));              // an instrumental outro
    Stereo b = makeWidePad(kRate, 10.0, 0.2, 5);      // an instrumental intro ...
    append(b, makeVoice(kRate, 20.0, 0.25, 9));       // ... then the vocal
    const auto pa = writeSong("lyric_it_a.wav", a);
    const auto pb = writeSong("lyric_it_b.wav", b);

    const Outcome out = play(pa, pb, TransitionIntelligence::Balanced);
    ASSERT_TRUE(out.report.valid);
    std::cout << "[  plan   ] " << out.report.label << " -- " << out.report.summary << "\n";
    EXPECT_TRUE(out.report.planned);
    EXPECT_FALSE(out.report.label.empty());
    EXPECT_FALSE(out.report.summary.empty());
    EXPECT_TRUE(out.report.vocalSafe) << out.report.summary;
    EXPECT_GT(out.report.seconds, 1.5);
    EXPECT_LE(out.report.seconds, 8.0 + 1e-6);
    EXPECT_EQ(out.report.sequence, 1u);
    // The two songs overlap by the transition's length (the second starts where the first one's fade begins).
    const double total = (static_cast<double>(a.size() + b.size()) / 2.0) / kRate;
    EXPECT_NEAR(static_cast<double>(out.frames) / kRate, total - out.report.seconds, 1.0);
    fs::remove(pa);
    fs::remove(pb);
}

TEST(AudioEngineIntelligentTransitionTest, TwoSongsThatSingThroughGetABriefCleanHandoffInStrictMode) {
    using namespace lyric::testing;
    const auto pa = writeSong("lyric_it_c.wav", makeVoice(kRate, 30.0));
    const auto pb = writeSong("lyric_it_d.wav", makeVoice(kRate, 30.0, 0.25, 4));
    const Outcome out = play(pa, pb, TransitionIntelligence::Strict);
    ASSERT_TRUE(out.report.valid);
    EXPECT_LE(out.report.seconds, 0.6);
    EXPECT_EQ(out.report.style, "Clean handoff");
    EXPECT_FALSE(out.report.vocalSafe);
    fs::remove(pa);
    fs::remove(pb);
}

TEST(AudioEngineIntelligentTransitionTest, WithIntelligenceOffTheOlderCrossfadeIsUsedAndReportedPlainly) {
    using namespace lyric::testing;
    const auto pa = writeSong("lyric_it_e.wav", makeVoice(kRate, 20.0));
    const auto pb = writeSong("lyric_it_f.wav", makeVoice(kRate, 20.0, 0.25, 4));
    const Outcome out = play(pa, pb, TransitionIntelligence::Off);
    ASSERT_TRUE(out.report.valid);
    EXPECT_FALSE(out.report.planned);
    EXPECT_EQ(out.report.style, "Smooth blend") << "legacy planned transition";
    fs::remove(pa);
    fs::remove(pb);
}
