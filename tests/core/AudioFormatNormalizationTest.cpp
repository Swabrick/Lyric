// Every track must reach the mixer in the engine's own format (sample rate and channel count), whatever the file is.

#include "Lyric/core/AudioEngine.hpp"
#include "support/RecordingSink.hpp"
#include "support/SyntheticMusic.hpp"
#include "support/WavWriter.hpp"
#include <gtest/gtest.h>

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

std::string writeTone(const std::string& name, int rate, int channels, double seconds, double hz) {
    const auto mono = lyric::testing::makeSineSamples(hz, 0.5, rate, seconds, 1);
    std::vector<float> samples;
    for (float s : mono) {
        for (int c = 0; c < channels; ++c) samples.push_back(c == 0 ? s : (channels == 2 ? s * 0.0f : s));  // stereo: right is silent
    }
    const fs::path path = fs::temp_directory_path() / name;
    lyric::testing::writeFile(path, lyric::testing::makeWavBytes(samples, rate, channels));
    return path.string();
}

std::vector<float> render(const std::vector<std::string>& files, double engineRate, int engineChannels) {
    auto owned = std::make_unique<RecordingSink>(2000);
    RecordingSink* sink = owned.get();
    AudioEngine engine(std::move(owned));
    EXPECT_TRUE(engine.prepare(engineRate, engineChannels));
    engine.setBs2bEnabled(false);
    engine.setCrossfadeDuration(0.0);
    for (const auto& f : files) engine.enqueue(f);
    EXPECT_TRUE(engine.start());
    const auto begin = std::chrono::steady_clock::now();
    while (engine.isRunning() && std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() < 60.0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    engine.stop();
    return sink->samples();
}

// Rising zero crossings per second of a mono-or-left-channel signal: the pitch.
double pitchHz(const std::vector<float>& samples, int channels, double rate, std::size_t fromFrame, std::size_t toFrame) {
    int crossings = 0;
    float previous = 0.0f;
    for (std::size_t f = fromFrame; f < toFrame && (f + 1) * static_cast<std::size_t>(channels) <= samples.size(); ++f) {
        const float v = samples[f * static_cast<std::size_t>(channels)];
        if (previous <= 0.0f && v > 0.0f) ++crossings;
        previous = v;
    }
    return crossings / (static_cast<double>(toFrame - fromFrame) / rate);
}

}  // namespace

TEST(AudioFormatNormalizationTest, AFileAtAnotherSampleRateKeepsItsLengthAndPitch) {
    const std::string file = writeTone("lyric_norm_44k.wav", 44100, 2, 2.0, 440.0);
    const auto out = render({file}, 48000.0, 2);
    const double frames = static_cast<double>(out.size()) / 2.0;
    EXPECT_NEAR(frames / 48000.0, 2.0, 0.05) << "two seconds of music last two seconds";
    EXPECT_NEAR(pitchHz(out, 2, 48000.0, 9600, 76800), 440.0, 6.0) << "and it is still an A";
}

TEST(AudioFormatNormalizationTest, AMonoFileComesOutOnBothChannels) {
    const std::string file = writeTone("lyric_norm_mono.wav", 48000, 1, 2.0, 440.0);
    const auto out = render({file}, 48000.0, 2);
    EXPECT_NEAR(static_cast<double>(out.size()) / 2.0 / 48000.0, 2.0, 0.05);
    double left = 0.0, right = 0.0;
    for (std::size_t f = 9600; f < 76800; ++f) {
        left += std::abs(out[f * 2]);
        right += std::abs(out[f * 2 + 1]);
    }
    EXPECT_GT(left, 100.0);
    EXPECT_NEAR(left, right, left * 0.01) << "a mono song is heard in both ears";
}

TEST(AudioFormatNormalizationTest, DifferentFormatsInARowAllPlayAtTheRightSpeed) {
    const std::string a = writeTone("lyric_norm_a.wav", 44100, 2, 1.0, 440.0);
    const std::string b = writeTone("lyric_norm_b.wav", 22050, 1, 1.0, 440.0);
    const std::string c = writeTone("lyric_norm_c.wav", 48000, 2, 1.0, 440.0);
    const auto out = render({a, b, c}, 48000.0, 2);
    EXPECT_NEAR(static_cast<double>(out.size()) / 2.0 / 48000.0, 3.0, 0.1) << "three one-second songs";
    for (int song = 0; song < 3; ++song) {
        const std::size_t from = static_cast<std::size_t>(song * 48000 + 9600);
        EXPECT_NEAR(pitchHz(out, 2, 48000.0, from, from + 24000), 440.0, 8.0) << "song " << song;
    }
}
