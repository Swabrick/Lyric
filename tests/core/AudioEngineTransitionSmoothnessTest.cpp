// The stutter at a song change: opening the next song takes time (a slow disk, a network), and the engine only
// keeps a short queue ahead of the speakers. If the next song is opened at the moment of the change, the queue runs
// dry and the speakers go quiet for a moment before it starts. Opening it ahead of time prevents that.

#include "Lyric/core/AudioEngine.hpp"
#include "support/RecordingSink.hpp"
#include "support/SyntheticMusic.hpp"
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

constexpr int kRate = 8000;

std::string writeTone(const std::string& name, double hz, double seconds) {
    const fs::path path = fs::temp_directory_path() / name;
    lyric::testing::writeFile(path, lyric::testing::makeWavBytes(lyric::testing::makeSineSamples(hz, 0.3, kRate, seconds, 1), kRate, 1));
    return path.string();
}

struct PlayResult {
    std::uint64_t starvations = 0;
    double wallSeconds = 0.0;
    double audioSeconds = 0.0;
};

// Plays two 5 s songs on a paced ("real time") sink while every song takes `openDelayMs` to open.
PlayResult playPair(double crossfadeSeconds, int openDelayMs, double prefetchSeconds) {
    const std::string a = writeTone("lyric_smooth_a.wav", 440.0, 5.0);
    const std::string b = writeTone("lyric_smooth_b.wav", 660.0, 5.0);
    auto sink = std::make_unique<RecordingSink>(kRate / 1000);
    RecordingSink& recorded = *sink;
    recorded.setRealTime(true);
    AudioEngine engine(std::move(sink));
    EXPECT_TRUE(engine.prepare(kRate, 1));
    engine.setCrossfadeDuration(crossfadeSeconds);
    engine.setPrefetchSeconds(prefetchSeconds);
    engine.setSlotOpenDelayForTesting(openDelayMs);
    engine.enqueue(a);
    engine.enqueue(b);
    const auto begin = std::chrono::steady_clock::now();
    EXPECT_TRUE(engine.start());
    while (engine.isRunning() && std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() < 60.0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    PlayResult r;
    r.wallSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    r.starvations = engine.telemetry().engineStarvations;
    r.audioSeconds = static_cast<double>(recorded.samples().size()) / kRate;
    engine.stop();
    fs::remove(a);
    fs::remove(b);
    return r;
}

}  // namespace

TEST(AudioEngineTransitionSmoothnessTest, OpeningTheNextSongLateStarvesTheSpeakers) {
    // The harness must be able to see the stutter: with the lead-time switched off, a slow open starves the queue.
    for (const double fade : {1.0, 0.0}) {
        const PlayResult r = playPair(fade, 700, 0.0);
        std::cout << "[ smooth ] no prefetch, fade " << fade << " s: " << r.starvations << " starvation(s), took "
                  << r.wallSeconds << " s for " << r.audioSeconds << " s of audio\n";
        EXPECT_GT(r.starvations, 0u) << "fade " << fade;
    }
}

TEST(AudioEngineTransitionSmoothnessTest, OpeningTheNextSongAheadOfTimeRemovesTheStutter) {
    for (const double fade : {1.0, 0.0}) {
        const PlayResult r = playPair(fade, 700, 10.0);
        std::cout << "[ smooth ] prefetch, fade " << fade << " s: " << r.starvations << " starvation(s), took "
                  << r.wallSeconds << " s for " << r.audioSeconds << " s of audio\n";
        EXPECT_EQ(r.starvations, 0u) << "fade " << fade;
        // No stall: the whole run takes about as long as the audio (plus the first song's own opening delay).
        EXPECT_LT(r.wallSeconds - r.audioSeconds, 1.3) << "fade " << fade;
    }
}

TEST(AudioEngineTransitionSmoothnessTest, ASongThatIsStillOpeningIsWaitedForWithoutSilence) {
    // The song opens only after the planned moment for the change (opening starts 3 s before the end, takes 2.5 s,
    // the 1 s fade was due 1 s before the end): the engine keeps playing the current song and changes when the next
    // one is ready (with a shorter fade) instead of going quiet.
    const PlayResult r = playPair(1.0, 2500, 3.0);
    std::cout << "[ smooth ] very slow open: " << r.starvations << " starvation(s), took " << r.wallSeconds << " s for "
              << r.audioSeconds << " s of audio\n";
    EXPECT_EQ(r.starvations, 0u);
}
