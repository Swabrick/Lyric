#include "Lyric/core/AudioDecoder.hpp"
#include "support/SyntheticMusic.hpp"
#include "support/WavWriter.hpp"
#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

using lyric::core::AudioDecoder;

namespace {

namespace fs = std::filesystem;

// Two seconds of 440 Hz followed by two seconds of 880 Hz, mono, 8 kHz.
std::string writeTwoTones(const std::string& name) {
    constexpr int rate = 8000;
    auto first = lyric::testing::makeSineSamples(440.0, 0.5, rate, 2.0, 1);
    const auto second = lyric::testing::makeSineSamples(880.0, 0.5, rate, 2.0, 1);
    first.insert(first.end(), second.begin(), second.end());
    const fs::path path = fs::temp_directory_path() / name;
    lyric::testing::writeFile(path, lyric::testing::makeWavBytes(first, rate, 1));
    return path.string();
}

std::vector<float> decodeFrom(const std::string& path, double startSeconds) {
    AudioDecoder decoder;
    AudioDecoder::StreamInfo info;
    std::vector<float> samples;
    const bool ok = decoder.decode(
        path, info,
        [&](const float* data, int frames) { samples.insert(samples.end(), data, data + frames * info.channelCount); },
        [] { return true; }, startSeconds);
    EXPECT_TRUE(ok);
    return samples;
}

int zeroCrossings(const std::vector<float>& samples, std::size_t from, std::size_t to) {
    int count = 0;
    for (std::size_t i = from + 1; i < to && i < samples.size(); ++i) {
        if ((samples[i - 1] < 0.0f) != (samples[i] < 0.0f)) {
            ++count;
        }
    }
    return count;
}

} // namespace

TEST(AudioDecoderSeekTest, StartingAtZeroDecodesTheWholeFile) {
    const auto path = writeTwoTones("lyric_seek_zero.wav");
    EXPECT_NEAR(static_cast<double>(decodeFrom(path, 0.0).size()), 32000.0, 4.0);
    fs::remove(path);
}

TEST(AudioDecoderSeekTest, StartingMidFileDeliversOnlyTheRemainingAudio) {
    const auto path = writeTwoTones("lyric_seek_mid.wav");
    EXPECT_NEAR(static_cast<double>(decodeFrom(path, 1.0).size()), 24000.0, 4.0);
    EXPECT_NEAR(static_cast<double>(decodeFrom(path, 3.25).size()), 6000.0, 4.0);
    fs::remove(path);
}

TEST(AudioDecoderSeekTest, FirstDeliveredSampleIsFromTheRequestedPosition) {
    const auto path = writeTwoTones("lyric_seek_content.wav");
    const auto fromThree = decodeFrom(path, 3.0);  // entirely inside the 880 Hz half
    ASSERT_GT(fromThree.size(), 7000u);
    // 880 Hz for 0.875 s -> about 2 * 880 * 0.875 = 1540 zero crossings.
    EXPECT_NEAR(zeroCrossings(fromThree, 0, 7000), 1540, 12);

    const auto fromOne = decodeFrom(path, 1.0);  // 440 Hz for the first 1 s
    EXPECT_NEAR(zeroCrossings(fromOne, 0, 7000), 770, 10);
    fs::remove(path);
}

TEST(AudioDecoderSeekTest, StartingPastTheEndDeliversNothingAndDoesNotFail) {
    const auto path = writeTwoTones("lyric_seek_past_end.wav");
    EXPECT_LT(decodeFrom(path, 10.0).size(), 8u);
    fs::remove(path);
}
