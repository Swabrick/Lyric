// Mono audio and the gapless switch of the Settings screen.

#include "Lyric/core/AudioEngine.hpp"
#include "support/RecordingSink.hpp"
#include "support/SyntheticMusic.hpp"
#include "support/WavWriter.hpp"
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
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
        if (std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() > seconds) return false;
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

std::string writeLeftOnly(const std::string& name, double seconds) {
    const auto mono = lyric::testing::makeSineSamples(440.0, 0.5, kRate, seconds, 1);
    std::vector<float> stereo;
    for (float s : mono) {
        stereo.push_back(s);
        stereo.push_back(0.0f);
    }
    const fs::path path = fs::temp_directory_path() / name;
    lyric::testing::writeFile(path, lyric::testing::makeWavBytes(stereo, kRate, 2));
    return path.string();
}

std::vector<float> render(const std::vector<std::string>& files, const std::function<void(AudioEngine&)>& configure) {
    auto owned = std::make_unique<RecordingSink>(2000);
    RecordingSink* sink = owned.get();
    AudioEngine engine(std::move(owned));
    EXPECT_TRUE(engine.prepare(kRate, 2));
    configure(engine);
    for (const auto& file : files) engine.enqueue(file);
    EXPECT_TRUE(engine.start());
    EXPECT_TRUE(waitFor([&] { return !engine.isRunning(); }));
    engine.stop();
    return sink->samples();
}

} // namespace

TEST(AudioEngineGaplessMonoTest, MonoPutsTheSameSoundInBothEars) {
    const std::string file = writeLeftOnly("lyric_mono_left_only.wav", 2.0);
    const auto stereo = render({file}, [](AudioEngine& e) { e.setBs2bEnabled(false); });
    const auto mono = render({file}, [](AudioEngine& e) { e.setBs2bEnabled(false); e.setMonoOutput(true); });
    EXPECT_LT(rms(stereo, 8000, 48000, 2, 1), 0.001) << "stereo: the right ear is silent";
    const double left = rms(mono, 8000, 48000, 2, 0);
    const double right = rms(mono, 8000, 48000, 2, 1);
    EXPECT_GT(right, 0.05) << "mono: the right ear now hears the song too";
    EXPECT_NEAR(left, right, 0.001);
}

TEST(AudioEngineGaplessMonoTest, MonoIsOffAndGaplessIsOnByDefault) {
    AudioEngine engine(std::make_unique<RecordingSink>(2000));
    EXPECT_FALSE(engine.monoOutput());
    EXPECT_TRUE(engine.gaplessEnabled());
}

TEST(AudioEngineGaplessMonoTest, TurningGaplessOffLeavesAShortPauseBetweenSongs) {
    const std::string a = writeLeftOnly("lyric_gap_a.wav", 1.5);
    const std::string b = writeLeftOnly("lyric_gap_b.wav", 1.5);
    const auto on = render({a, b}, [](AudioEngine& e) { e.setCrossfadeDuration(0.0); e.setGaplessEnabled(true); });
    const auto off = render({a, b}, [](AudioEngine& e) { e.setCrossfadeDuration(0.0); e.setGaplessEnabled(false); });
    const double extraSeconds = (static_cast<double>(off.size()) - static_cast<double>(on.size())) / (2.0 * kRate);
    EXPECT_NEAR(extraSeconds, AudioEngine::kTrackGapSeconds, 0.05);
}

TEST(AudioEngineGaplessMonoTest, ACrossfadeStillOverlapsTheSongsWhenGaplessIsOff) {
    const std::string a = writeLeftOnly("lyric_gap_c.wav", 3.0);
    const std::string b = writeLeftOnly("lyric_gap_d.wav", 3.0);
    const auto off = render({a, b}, [](AudioEngine& e) { e.setCrossfadeDuration(1.0); e.setGaplessEnabled(false); });
    const double seconds = static_cast<double>(off.size()) / (2.0 * kRate);
    EXPECT_LT(seconds, 6.0) << "overlapping songs are shorter than the two end to end";
}
