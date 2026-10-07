#include "Lyric/core/LoudnessMeter.hpp"
#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <vector>

using lyric::core::dbToLinear;
using lyric::core::loudnessGainDb;
using lyric::core::LoudnessMeter;
using lyric::core::measureFileLoudness;

namespace {

// Interleaved sine, identical in every channel, `dbfs` = peak level.
std::vector<float> makeTone(double frequency, double dbfs, int sampleRate, double seconds,
                            int channels) {
    const auto frames = static_cast<std::size_t>(sampleRate * seconds);
    const double amplitude = std::pow(10.0, dbfs / 20.0);
    std::vector<float> samples(frames * static_cast<std::size_t>(channels));
    for (std::size_t i = 0; i < frames; ++i) {
        const auto s = static_cast<float>(
            amplitude * std::sin(2.0 * std::numbers::pi * frequency * static_cast<double>(i) / sampleRate));
        for (int c = 0; c < channels; ++c) {
            samples[i * static_cast<std::size_t>(channels) + static_cast<std::size_t>(c)] = s;
        }
    }
    return samples;
}

double measure(const std::vector<float>& samples, int sampleRate, int channels) {
    LoudnessMeter meter(sampleRate, channels);
    meter.process(samples.data(), samples.size() / static_cast<std::size_t>(channels));
    const auto lufs = meter.integratedLoudness();
    return lufs.value_or(-1000.0);
}

} // namespace

TEST(LoudnessMeterTest, EbuReferenceToneReadsMinus23Lufs) {
    // EBU R128 calibration: stereo 997 Hz sine at -23 dBFS = -23.0 LUFS.
    for (int rate : {44100, 48000}) {
        EXPECT_NEAR(measure(makeTone(997.0, -23.0, rate, 5.0, 2), rate, 2), -23.0, 0.05);
    }
}

TEST(LoudnessMeterTest, LoudnessTracksLevelDecibelForDecibel) {
    const double quiet = measure(makeTone(997.0, -30.0, 48000, 5.0, 2), 48000, 2);
    const double loud = measure(makeTone(997.0, -20.0, 48000, 5.0, 2), 48000, 2);
    EXPECT_NEAR(loud - quiet, 10.0, 0.01);
}

TEST(LoudnessMeterTest, StereoIsAboutThreeDecibelsLouderThanMonoOfTheSameSignal) {
    const double mono = measure(makeTone(997.0, -23.0, 48000, 5.0, 1), 48000, 1);
    const double stereo = measure(makeTone(997.0, -23.0, 48000, 5.0, 2), 48000, 2);
    EXPECT_NEAR(stereo - mono, 3.01, 0.02);
}

TEST(LoudnessMeterTest, KWeightingCutsDeepBassAndBoostsTreble) {
    const double mid = measure(makeTone(997.0, -23.0, 48000, 5.0, 2), 48000, 2);
    const double bass = measure(makeTone(50.0, -23.0, 48000, 5.0, 2), 48000, 2);
    const double treble = measure(makeTone(10000.0, -23.0, 48000, 5.0, 2), 48000, 2);
    EXPECT_LT(bass, mid - 3.0);
    EXPECT_GT(treble, mid + 2.5);
}

TEST(LoudnessMeterTest, SilenceHasNoLoudness) {
    LoudnessMeter meter(48000, 2);
    const std::vector<float> silence(48000 * 2 * 3, 0.0f);
    meter.process(silence.data(), silence.size() / 2);
    EXPECT_FALSE(meter.integratedLoudness().has_value());
}

TEST(LoudnessMeterTest, LessThanOneBlockOfAudioHasNoLoudnessYet) {
    LoudnessMeter meter(48000, 2);
    const auto tone = makeTone(997.0, -23.0, 48000, 0.3, 2);  // < 400 ms
    meter.process(tone.data(), tone.size() / 2);
    EXPECT_EQ(meter.blockCount(), 0u);
    EXPECT_FALSE(meter.integratedLoudness().has_value());
}

TEST(LoudnessMeterTest, RelativeGateIgnoresLongQuietPassages) {
    // 5 s loud followed by 5 s that is 30 dB quieter. The quiet half is
    // far below (average - 10 LU), so gating must discard it. The result
    // lands within ~0.2 LU of the loud half alone (a few 400 ms blocks
    // straddle the loud/quiet boundary and survive the gate), whereas
    // WITHOUT gating the average would be about -26 LUFS.
    auto samples = makeTone(997.0, -23.0, 48000, 5.0, 2);
    const auto quiet = makeTone(997.0, -53.0, 48000, 5.0, 2);
    samples.insert(samples.end(), quiet.begin(), quiet.end());

    EXPECT_NEAR(measure(samples, 48000, 2), -23.0, 0.25);
}

TEST(LoudnessMeterTest, ChunkSizeDoesNotChangeTheResult) {
    const auto tone = makeTone(440.0, -20.0, 48000, 4.0, 2);
    const double oneShot = measure(tone, 48000, 2);

    LoudnessMeter meter(48000, 2);
    const std::size_t totalFrames = tone.size() / 2;
    std::size_t done = 0;
    std::size_t chunk = 1;
    while (done < totalFrames) {
        const std::size_t n = std::min(chunk, totalFrames - done);
        meter.process(tone.data() + done * 2, n);
        done += n;
        chunk = chunk * 3 + 7;  // 1, 10, 37, 118 ... odd sizes on purpose
    }
    ASSERT_TRUE(meter.integratedLoudness().has_value());
    EXPECT_NEAR(*meter.integratedLoudness(), oneShot, 1e-9);
}

TEST(LoudnessMeterTest, ResetForgetsEarlierAudio) {
    LoudnessMeter meter(48000, 2);
    const auto loud = makeTone(997.0, -10.0, 48000, 3.0, 2);
    meter.process(loud.data(), loud.size() / 2);
    meter.reset();
    const auto reference = makeTone(997.0, -23.0, 48000, 5.0, 2);
    meter.process(reference.data(), reference.size() / 2);
    ASSERT_TRUE(meter.integratedLoudness().has_value());
    EXPECT_NEAR(*meter.integratedLoudness(), -23.0, 0.05);
}

TEST(LoudnessMeterTest, GainHelpersMatchTheMath) {
    EXPECT_DOUBLE_EQ(loudnessGainDb(-18.0), -5.0);
    EXPECT_DOUBLE_EQ(loudnessGainDb(-30.0, -14.0), 16.0);
    EXPECT_NEAR(dbToLinear(6.0206), 2.0, 1e-3);
    EXPECT_DOUBLE_EQ(dbToLinear(0.0), 1.0);
}

TEST(LoudnessMeterTest, MeasuresALoudnessOfAFileOnDisk) {
    namespace fs = std::filesystem;
    const fs::path path = fs::temp_directory_path() / "lyric_loudness_test.wav";

    // Write a 16-bit stereo 48 kHz WAV containing the -23 dBFS reference tone.
    const auto tone = makeTone(997.0, -23.0, 48000, 5.0, 2);
    {
        std::ofstream out(path, std::ios::binary);
        auto put = [&out](std::uint32_t value, int bytes) {
            for (int i = 0; i < bytes; ++i) {
                out.put(static_cast<char>((value >> (8 * i)) & 0xFF));
            }
        };
        const auto dataBytes = static_cast<std::uint32_t>(tone.size() * 2);
        out.write("RIFF", 4);
        put(36 + dataBytes, 4);
        out.write("WAVEfmt ", 8);
        put(16, 4);
        put(1, 2);
        put(2, 2);
        put(48000, 4);
        put(48000 * 2 * 2, 4);
        put(4, 2);
        put(16, 2);
        out.write("data", 4);
        put(dataBytes, 4);
        for (float sample : tone) {
            const auto value = static_cast<std::int16_t>(std::lround(sample * 32767.0f));
            put(static_cast<std::uint16_t>(value), 2);
        }
    }

    const auto lufs = measureFileLoudness(path.string());
    ASSERT_TRUE(lufs.has_value());
    EXPECT_NEAR(*lufs, -23.0, 0.1);
    fs::remove(path);

    EXPECT_FALSE(measureFileLoudness("definitely/not/a/real/file.wav").has_value());
}
