// Tempo-synced transitions: the incoming song is played a little faster or slower during the fade so that its
// beats stay on the outgoing song's beats, then eases back to its own speed.

#include "Lyric/core/AudioEngine.hpp"
#include "Lyric/core/TrackAnalysisCache.hpp"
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
using lyric::core::TransitionMode;
using lyric::core::TransitionOptions;
using lyric::testing::RecordingSink;

namespace {

namespace fs = std::filesystem;
constexpr double kRate = 11025.0;

std::string writeDrums(const std::string& name, double bpm, double firstBeat, double seconds) {
    const auto drums = lyric::testing::makeDrumTrack(bpm, firstBeat, seconds, static_cast<int>(kRate));
    const fs::path path = fs::temp_directory_path() / name;
    lyric::testing::writeFile(path, lyric::testing::makeWavBytes(drums, static_cast<int>(kRate), 1));
    return path.string();
}

struct Log {
    std::mutex mutex;
    std::vector<std::string> lines;
    void add(const std::string& line) { std::lock_guard<std::mutex> lock(mutex); lines.push_back(line); }
    bool contains(const std::string& text) {
        std::lock_guard<std::mutex> lock(mutex);
        return std::any_of(lines.begin(), lines.end(), [&](const std::string& l) { return l.find(text) != std::string::npos; });
    }
    std::string all() { std::lock_guard<std::mutex> lock(mutex); std::string t; for (auto& l : lines) t += "\n  " + l; return t; }
};

struct Result {
    std::vector<float> samples;
    bool tempoSyncLogged = false;
    std::string log;
};

Result run(const std::string& a, const std::string& b, bool tempoSync) {
    auto cache = std::make_shared<lyric::core::TrackAnalysisCache>();
    for (const auto& path : {a, b}) cache->request(path);
    for (const auto& path : {a, b}) cache->waitFor(path, std::chrono::seconds(120));
    auto sink = std::make_unique<RecordingSink>();
    RecordingSink& recorded = *sink;
    AudioEngine engine(std::move(sink));
    EXPECT_TRUE(engine.prepare(kRate, 1));
    Log log;
    engine.setTransitionLogger([&log](const std::string& line) { log.add(line); });
    engine.setTransitionMode(TransitionMode::Smart);
    engine.setCrossfadeDuration(4.0);
    TransitionOptions options;
    options.tempoSync = tempoSync;
    options.matchLoudness = false;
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
    engine.stop();
    Result r;
    r.samples = recorded.samples();
    r.tempoSyncLogged = log.contains("Tempo sync");
    r.log = log.all();
    return r;
}

// Times (seconds) of the drum hits: the first sample over the threshold after a quiet gap.
std::vector<double> hits(const std::vector<float>& x, double from, double to) {
    std::vector<double> out;
    std::size_t lastHit = 0;
    bool haveLast = false;
    for (std::size_t i = static_cast<std::size_t>(from * kRate); i < x.size() && i < static_cast<std::size_t>(to * kRate); ++i) {
        if (std::abs(x[i]) > 0.35f && (!haveLast || i - lastHit > static_cast<std::size_t>(0.25 * kRate))) {
            out.push_back(static_cast<double>(i) / kRate);
            lastHit = i;
            haveLast = true;
        }
    }
    return out;
}

double meanInterval(const std::vector<double>& t) {
    if (t.size() < 3) return 0.0;
    return (t.back() - t.front()) / static_cast<double>(t.size() - 1);
}

}  // namespace

TEST(AudioEngineTempoSyncTest, ASlightlyFasterSongIsPlayedAtTheOutgoingTempoThenEasesBack) {
    const auto a = writeDrums("lyric_tempo_a.wav", 120.0, 0.3, 40.0);
    const auto b = writeDrums("lyric_tempo_b.wav", 126.0, 0.3, 40.0);
    const Result synced = run(a, b, true);
    const Result plain = run(a, b, false);
    ASSERT_TRUE(synced.tempoSyncLogged) << "no tempo sync was logged. Engine log:" << synced.log;
    EXPECT_FALSE(plain.tempoSyncLogged);

    // The second song starts its own stretch of drums 4 s fade + a little after the first song's last solo beats:
    // look at where the incoming song has become the only one (fade end) for the next few seconds.
    // Fade start is the closing beat grid of A near 36 s; the fade lasts 4 s.
    const double fadeEnd = 40.0;
    const auto early = hits(synced.samples, fadeEnd + 0.1, fadeEnd + 2.1);
    const auto earlyPlain = hits(plain.samples, fadeEnd + 0.1, fadeEnd + 2.1);
    ASSERT_GE(early.size(), 4u);
    ASSERT_GE(earlyPlain.size(), 4u);
    // Right after the fade the synced song still beats at (nearly) the outgoing tempo, 0.5 s per beat, and eases
    // towards its own 0.476 s over 6 s (the window 0.1 s to 2.1 s after the fade averages about 0.495 s);
    // the unsynced one is already at its own 60/126 = 0.476 s.
    EXPECT_NEAR(meanInterval(early), 0.5 - (0.5 - 60.0 / 126.0) * (1.1 / 6.0), 0.005);
    EXPECT_NEAR(meanInterval(earlyPlain), 60.0 / 126.0, 0.004);

    // After the glide (6 s) it is back at its own tempo.
    const auto late = hits(synced.samples, fadeEnd + 9.0, fadeEnd + 14.0);
    ASSERT_GE(late.size(), 6u);
    EXPECT_NEAR(meanInterval(late), 60.0 / 126.0, 0.004);

    // The song is slower at first, so the whole thing is a little longer than without tempo sync.
    const double extra = (static_cast<double>(synced.samples.size()) - static_cast<double>(plain.samples.size())) / kRate;
    EXPECT_GT(extra, 0.1);
    EXPECT_LT(extra, 0.6);
    fs::remove(a);
    fs::remove(b);
}

TEST(AudioEngineTempoSyncTest, TemposAlreadyTheSameAreLeftAlone) {
    const auto a = writeDrums("lyric_tempo_c.wav", 120.0, 0.3, 30.0);
    const auto b = writeDrums("lyric_tempo_d.wav", 120.0, 0.15, 30.0);
    const Result r = run(a, b, true);
    EXPECT_FALSE(r.tempoSyncLogged) << r.log;
    fs::remove(a);
    fs::remove(b);
}
