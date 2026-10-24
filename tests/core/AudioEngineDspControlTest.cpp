// The UI changes EQ bands and the headphone crossfeed while audio plays. The
// engine must apply those changes on its own thread (no data races) and they
// must actually change the sound.

#include "Lyric/core/AudioEngine.hpp"
#include "Lyric/core/PluginLoader.hpp"
#include "support/RecordingSink.hpp"
#include "support/SyntheticMusic.hpp"
#include "support/WavWriter.hpp"
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <algorithm>
#include <functional>
#include <memory>
#include <thread>

using lyric::core::AudioEngine;
using lyric::testing::RecordingSink;

namespace {

namespace fs = std::filesystem;
constexpr int kRate = 16000;

bool waitFor(const std::function<bool()>& condition, double seconds = 30.0) {
    const auto begin = std::chrono::steady_clock::now();
    while (!condition()) {
        if (std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() > seconds) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return true;
}

double rms(const std::vector<float>& samples, std::size_t from, std::size_t to, int channels, int channel) {
    double sum = 0.0;
    std::size_t n = 0;
    for (std::size_t i = from; i + static_cast<std::size_t>(channels) <= std::min(to, samples.size()); i += static_cast<std::size_t>(channels)) {
        const double v = samples[i + static_cast<std::size_t>(channel)];
        sum += v * v;
        ++n;
    }
    return n == 0 ? 0.0 : std::sqrt(sum / static_cast<double>(n));
}

std::string writeMono(const std::string& name, double hz, double seconds, double amplitude) {
    const fs::path path = fs::temp_directory_path() / name;
    lyric::testing::writeFile(path, lyric::testing::makeWavBytes(lyric::testing::makeSineSamples(hz, amplitude, kRate, seconds, 1), kRate, 1));
    return path.string();
}

/// Left channel only, right silent: the hardest "hard-panned" case.
std::string writeLeftOnly(const std::string& name, double hz, double seconds) {
    const auto mono = lyric::testing::makeSineSamples(hz, 0.5, kRate, seconds, 1);
    std::vector<float> stereo;
    stereo.reserve(mono.size() * 2);
    for (float s : mono) {
        stereo.push_back(s);
        stereo.push_back(0.0f);
    }
    const fs::path path = fs::temp_directory_path() / name;
    lyric::testing::writeFile(path, lyric::testing::makeWavBytes(stereo, kRate, 2));
    return path.string();
}

/// Plays one file through a fresh engine and returns what reached the sink.
std::vector<float> render(const std::string& file, int channels, const std::function<void(AudioEngine&)>& configure) {
    auto owned = std::make_unique<RecordingSink>(2000);
    RecordingSink* sink = owned.get();
    AudioEngine engine(std::move(owned));
    EXPECT_TRUE(engine.prepare(kRate, channels));
    configure(engine);
    engine.enqueue(file);
    EXPECT_TRUE(engine.start());
    EXPECT_TRUE(waitFor([&] { return !engine.isRunning(); }));
    engine.stop();  // joins the sink thread: its recording is only safe to read once it has stopped
    return sink->samples();
}

} // namespace

TEST(AudioEngineDspControlTest, BoostingTheBandOfATonePlayedMakesItLouder) {
    const std::string file = writeMono("lyric_dsp_tone1k.wav", 1000.0, 2.0, 0.1);
    const auto flat = render(file, 1, [](AudioEngine&) {});
    const auto boosted = render(file, 1, [](AudioEngine& e) { e.setEqBandGain(5, 12.0); });
    const double flatLevel = rms(flat, 4000, 24000, 1, 0);
    const double boostedLevel = rms(boosted, 4000, 24000, 1, 0);
    ASSERT_GT(flatLevel, 0.01);
    EXPECT_GT(boostedLevel / flatLevel, 2.5) << "+12 dB is about x4; a clearly audible boost is required";
}

TEST(AudioEngineDspControlTest, CuttingADifferentBandLeavesTheToneAlone) {
    const std::string file = writeMono("lyric_dsp_tone1k_b.wav", 1000.0, 2.0, 0.1);
    const auto flat = render(file, 1, [](AudioEngine&) {});
    const auto other = render(file, 1, [](AudioEngine& e) { e.setEqBandGain(0, -12.0); });
    EXPECT_NEAR(rms(other, 4000, 24000, 1, 0) / rms(flat, 4000, 24000, 1, 0), 1.0, 0.1);
}

TEST(AudioEngineDspControlTest, BandGainsAreAppliedWhileTheEngineIsPlaying) {
    // Long enough that the engine (which runs about 5 s ahead of the speakers) has not yet processed the end
    // of the clip when the gain changes: a change is heard once that look-ahead has drained.
    const std::string file = writeMono("lyric_dsp_tone1k_live.wav", 1000.0, 30.0, 0.1);
    auto owned = std::make_unique<RecordingSink>(500);  // roughly 30x real time
    RecordingSink* sink = owned.get();
    AudioEngine engine(std::move(owned));
    ASSERT_TRUE(engine.prepare(kRate, 1));
    engine.enqueue(file);
    ASSERT_TRUE(engine.start());
    ASSERT_TRUE(waitFor([&] { return sink->recordedCount() > 8000; }));
    engine.setEqBandGain(5, 12.0);
    ASSERT_TRUE(waitFor([&] { return !engine.isRunning(); }));
    const auto& samples = sink->samples();
    ASSERT_GT(samples.size(), 300000u);
    const double before = rms(samples, 2000, 6000, 1, 0);
    const double after = rms(samples, samples.size() - 20000, samples.size() - 4000, 1, 0);
    EXPECT_GT(after / before, 2.5);
}

TEST(AudioEngineDspControlTest, OutOfRangeBandsAreIgnored) {
    AudioEngine engine;
    engine.setEqBandGain(-1, 6.0);
    engine.setEqBandGain(10, 6.0);
    engine.setEqBandGain(1000, 6.0);
    SUCCEED();
}

TEST(AudioEngineDspControlTest, CrossfeedLeaksAHardPannedSignalIntoTheOtherEarAndOffDoesNot) {
    const std::string file = writeLeftOnly("lyric_dsp_left_only.wav", 440.0, 2.0);
    const auto on = render(file, 2, [](AudioEngine& e) { e.setBs2bEnabled(true); });
    const auto off = render(file, 2, [](AudioEngine& e) { e.setBs2bEnabled(false); });
    const double rightOn = rms(on, 8000, 48000, 2, 1);
    const double rightOff = rms(off, 8000, 48000, 2, 1);
    EXPECT_GT(rightOn, 0.02) << "crossfeed must put some of the left signal in the right ear";
    EXPECT_LT(rightOff, 0.001) << "with crossfeed off the right channel stays silent";
}

TEST(AudioEngineDspControlTest, AStrongerCrossfeedPresetMixesMoreIntoTheOtherEar) {
    const std::string file = writeLeftOnly("lyric_dsp_left_only2.wav", 440.0, 2.0);
    const auto weak = render(file, 2, [](AudioEngine& e) { e.setBs2bPreset(lyric::core::BS2B::Preset::Weak); });
    const auto strong = render(file, 2, [](AudioEngine& e) { e.setBs2bPreset(lyric::core::BS2B::Preset::Strong); });
    EXPECT_GT(rms(strong, 8000, 48000, 2, 1), rms(weak, 8000, 48000, 2, 1));
}

TEST(AudioEngineDspControlTest, AnAudioFilterPluginProcessesTheSoundAndCanBeRemoved) {
    const auto loaded = lyric::core::loadPlugin(LYRIC_TEST_PLUGIN_PATH);  // halves the volume
    ASSERT_TRUE(loaded) << loaded.error;
    const std::string file = writeMono("lyric_dsp_plugin_tone.wav", 1000.0, 2.0, 0.2);
    const auto plain = render(file, 1, [](AudioEngine&) {});
    const auto filtered = render(file, 1, [&](AudioEngine& e) { e.setPluginFilters({loaded.plugin}); });
    const double ratio = rms(filtered, 4000, 24000, 1, 0) / rms(plain, 4000, 24000, 1, 0);
    EXPECT_NEAR(ratio, 0.5, 0.05);
    const auto removed = render(file, 1, [&](AudioEngine& e) { e.setPluginFilters({loaded.plugin}); e.setPluginFilters({}); });
    EXPECT_NEAR(rms(removed, 4000, 24000, 1, 0) / rms(plain, 4000, 24000, 1, 0), 1.0, 0.02);
    const auto twice = render(file, 1, [&](AudioEngine& e) { e.setPluginFilters({loaded.plugin, loaded.plugin}); });
    EXPECT_NEAR(rms(twice, 4000, 24000, 1, 0) / rms(plain, 4000, 24000, 1, 0), 0.25, 0.04) << "two instances apply in order";
}
