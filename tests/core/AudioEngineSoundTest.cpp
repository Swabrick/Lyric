// The engine end to end with the sound upgrade: loudness balance across songs, how soon a control is heard, the
// safety limiter, and the telemetry the diagnostics page reads.

#include "Lyric/core/AudioEngine.hpp"
#include "support/RecordingSink.hpp"
#include "support/SyntheticMusic.hpp"
#include "support/WavWriter.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <iostream>
#include <thread>

using namespace lyric::core;
using lyric::testing::RecordingSink;
namespace fs = std::filesystem;

namespace {

constexpr int kRate = 44100;

std::string writeTone(const std::string& name, double hz, double amp, double seconds, int channels = 2) {
    const fs::path path = fs::temp_directory_path() / name;
    lyric::testing::writeFile(path, lyric::testing::makeWavBytes(lyric::testing::makeSineSamples(hz, amp, kRate, seconds, channels), kRate, channels));
    return path.string();
}

bool waitUntil(const std::function<bool()>& c, double seconds = 30.0) {
    const auto begin = std::chrono::steady_clock::now();
    while (!c()) {
        if (std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() > seconds) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return true;
}

double rmsOf(const std::vector<float>& v, std::size_t from, std::size_t to) {
    double s = 0.0;
    for (std::size_t i = from; i < to && i < v.size(); ++i) s += static_cast<double>(v[i]) * v[i];
    return std::sqrt(s / static_cast<double>(std::max<std::size_t>(1, to - from)));
}
double db(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }

struct Rig {
    RecordingSink* sink = nullptr;
    std::unique_ptr<AudioEngine> engine;
    explicit Rig(int samplesPerMs, int channels = 2) {
        auto owned = std::make_unique<RecordingSink>(samplesPerMs);
        sink = owned.get();
        engine = std::make_unique<AudioEngine>(std::move(owned));
        EXPECT_TRUE(engine->prepare(kRate, channels));
    }
};

}  // namespace

TEST(AudioEngineSoundTest, BalancedModeBringsQuietAndLoudSongsCloser) {
    const auto quiet = writeTone("lyric_snd_quiet.wav", 997.0, 0.1, 4.0);
    const auto loud = writeTone("lyric_snd_loud.wav", 997.0, 0.4, 4.0);

    auto cache = std::make_shared<LoudnessCache>();
    cache->request(quiet);
    cache->request(loud);
    ASSERT_EQ(cache->waitFor(quiet, std::chrono::seconds(20)), LoudnessCache::State::Ready);
    ASSERT_EQ(cache->waitFor(loud, std::chrono::seconds(20)), LoudnessCache::State::Ready);

    for (const bool balanced : {false, true}) {
        Rig rig(0);
        rig.engine->setLoudnessCache(cache);
        rig.engine->setCrossfadeDuration(0.0);
        LoudnessSettings s;
        s.mode = balanced ? LoudnessMode::Balanced : LoudnessMode::Off;
        rig.engine->setLoudnessSettings(s);
        rig.engine->enqueue(quiet);
        rig.engine->enqueue(loud);
        ASSERT_TRUE(rig.engine->start());
        ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == TransportSnapshot::State::Finished; }));
        rig.engine->stop();
        const auto& out = rig.sink->samples();
        const std::size_t perTrack = static_cast<std::size_t>(4.0 * kRate) * 2;
        ASSERT_GT(out.size(), perTrack * 2 - 8000);
        const double a = db(rmsOf(out, perTrack / 2, perTrack - 20000));            // the middle of the quiet song
        const double b = db(rmsOf(out, perTrack + perTrack / 2, perTrack * 2 - 20000));  // the middle of the loud one
        if (balanced) {
            EXPECT_LT(std::abs(b - a), 1.5) << "quiet " << a << " dB, loud " << b << " dB";
        } else {
            EXPECT_NEAR(b - a, 12.0, 0.5);  // untouched: 0.4 against 0.1 is 12 dB
        }
    }
    fs::remove(quiet);
    fs::remove(loud);
}

TEST(AudioEngineSoundTest, TheLoudnessStatusReportsWhatWasDone) {
    const auto path = writeTone("lyric_snd_status.wav", 997.0, 0.1, 3.0);
    auto cache = std::make_shared<LoudnessCache>();
    cache->request(path);
    ASSERT_EQ(cache->waitFor(path, std::chrono::seconds(20)), LoudnessCache::State::Ready);

    Rig rig(0);
    rig.engine->setLoudnessCache(cache);
    LoudnessSettings s;
    s.mode = LoudnessMode::Balanced;
    rig.engine->setLoudnessSettings(s);
    rig.engine->enqueue(path);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == TransportSnapshot::State::Finished; }));
    const LoudnessStatus st = rig.engine->loudnessStatus();
    rig.engine->stop();
    EXPECT_TRUE(st.active);
    EXPECT_TRUE(st.measured);
    EXPECT_FALSE(st.pending);
    EXPECT_EQ(st.path, path);
    EXPECT_NEAR(st.targetLufs, -16.0, 1e-9);
    EXPECT_NEAR(st.appliedDb, st.targetLufs - st.integratedLufs, 0.01);  // a -20 LUFS song needs about +4 dB: inside the limits
    fs::remove(path);
}

TEST(AudioEngineSoundTest, AnEqChangeIsHeardWithinAFractionOfASecond) {
    // Real-time sink. The engine used to mix ~5 s ahead, so this took seconds; now it must be well under one.
    const auto path = writeTone("lyric_snd_latency.wav", 1000.0, 0.05, 12.0, 1);
    Rig rig(kRate / 1000, 1);   // samples per ms = real time for 44.1 kHz mono
    ASSERT_TRUE(rig.engine->prepare(kRate, 1));
    rig.engine->enqueue(path);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > static_cast<std::size_t>(kRate / 2); }));
    const std::size_t at = rig.sink->recordedCount();
    rig.engine->setEqBandGain(5, 12.0);  // +12 dB at 1 kHz
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > at + static_cast<std::size_t>(kRate * 1.5); }));
    const auto samples = rig.sink->samples();
    rig.engine->stop();

    const double baseline = rmsOf(samples, at - 4000, at - 1000);
    std::size_t heardAt = 0;
    for (std::size_t i = at; i + 441 < samples.size(); i += 441) {
        if (rmsOf(samples, i, i + 441) > baseline * 2.0) { heardAt = i; break; }  // +6 dB: the first clear change
    }
    ASSERT_GT(heardAt, 0u) << "the change was never heard";
    const double secondsToHear = static_cast<double>(heardAt - at) / kRate;
    std::cout << "[  sound  ] an EQ change was heard " << static_cast<int>(secondsToHear * 1000.0) << " ms after it was made\n";
    EXPECT_LT(secondsToHear, 0.8) << "EQ change took " << secondsToHear << " s to be heard";
    fs::remove(path);
}

TEST(AudioEngineSoundTest, TheLimiterKeepsEvenABoostedLoudSongUnderTheCeiling) {
    const auto path = writeTone("lyric_snd_hot.wav", 1000.0, 0.9, 3.0, 1);
    Rig rig(0, 1);
    ASSERT_TRUE(rig.engine->prepare(kRate, 1));
    rig.engine->setEqBandGain(5, 12.0);
    rig.engine->enqueue(path);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == TransportSnapshot::State::Finished; }));
    rig.engine->stop();
    double peak = 0.0;
    for (std::size_t i = kRate / 2; i < rig.sink->samples().size(); ++i) peak = std::max(peak, static_cast<double>(std::abs(rig.sink->samples()[i])));
    EXPECT_LE(peak, std::pow(10.0, -1.0 / 20.0) + 1e-3);
    EXPECT_EQ(rig.engine->telemetry().dsp.guardActivations, 0u);
    EXPECT_GT(rig.engine->telemetry().dsp.limitedFrames, 0u);
    fs::remove(path);
}

TEST(AudioEngineSoundTest, AutoHeadroomKeepsAnEqBoostFromReachingTheLimiter) {
    const auto path = writeTone("lyric_snd_headroom.wav", 1000.0, 0.5, 3.0, 1);
    Rig rig(0, 1);
    ASSERT_TRUE(rig.engine->prepare(kRate, 1));
    rig.engine->setAutoHeadroom(true);
    rig.engine->setEqBandGain(5, 12.0);
    rig.engine->enqueue(path);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.engine->snapshot().state == TransportSnapshot::State::Finished; }));
    const EngineTelemetry t = rig.engine->telemetry();
    rig.engine->stop();
    EXPECT_NEAR(t.dsp.eqBoostDb, 12.0, 0.2);
    EXPECT_LT(t.dsp.preampDb, -12.0);
    fs::remove(path);
}

TEST(AudioEngineSoundTest, TelemetryReportsTheQueueAndTheLatencyEstimate) {
    Rig rig(0);
    const EngineTelemetry t = rig.engine->telemetry();
    EXPECT_EQ(t.outputQueueMs, 150);
    EXPECT_GE(t.estimatedLatencyMs, 150.0);
    EXPECT_LT(t.estimatedLatencyMs, 300.0);
    rig.engine->setOutputQueueMs(1);
    EXPECT_GE(rig.engine->outputQueueMs(), 40);
}

TEST(AudioEngineSoundTest, TheBassStageCanBeSwitchedOnWhilePlaying) {
    const auto path = writeTone("lyric_snd_bass.wav", 80.0, 0.1, 6.0, 1);
    Rig rig(kRate / 1000, 1);
    ASSERT_TRUE(rig.engine->prepare(kRate, 1));
    rig.engine->enqueue(path);
    ASSERT_TRUE(rig.engine->start());
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > static_cast<std::size_t>(kRate / 2); }));
    const std::size_t at = rig.sink->recordedCount();
    BassSettings b;
    b.enabled = true;
    b.intensity = 1.0;
    rig.engine->setBass(b);
    ASSERT_TRUE(waitUntil([&] { return rig.sink->recordedCount() > at + static_cast<std::size_t>(kRate * 1.5); }));
    const auto samples = rig.sink->samples();
    rig.engine->stop();
    const double before = rmsOf(samples, at - 8000, at - 1000);
    const double after = rmsOf(samples, at + static_cast<std::size_t>(kRate * 1.0), at + static_cast<std::size_t>(kRate * 1.4));
    EXPECT_GT(db(after) - db(before), 3.0);  // an 80 Hz tone gets a clearly audible lift
    fs::remove(path);
}
