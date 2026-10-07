#include "Lyric/visual/SpectrumAnalyzer.hpp"
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

using lyric::visual::SpectrumAnalyzer;
using lyric::visual::SpectrumOptions;

namespace {

constexpr int kRate = 48000;
constexpr std::size_t kFft = 2048;
constexpr double kBinHz = static_cast<double>(kRate) / static_cast<double>(kFft);  // 23.4375

// Interleaved multi-channel sine. `amplitudes[c]` is the amplitude of channel c.
std::vector<float> makeSine(double frequency, std::vector<double> amplitudes, std::size_t frames) {
    const std::size_t channels = amplitudes.size();
    std::vector<float> samples(frames * channels);
    for (std::size_t i = 0; i < frames; ++i) {
        const double phase = std::sin(2.0 * std::numbers::pi * frequency * static_cast<double>(i) / kRate);
        for (std::size_t c = 0; c < channels; ++c) {
            samples[i * channels + c] = static_cast<float>(amplitudes[c] * phase);
        }
    }
    return samples;
}

std::size_t loudestBand(const std::vector<float>& bars) {
    return static_cast<std::size_t>(std::max_element(bars.begin(), bars.end()) - bars.begin());
}

} // namespace

TEST(SpectrumAnalyzerTest, SineWaveLightsTheBandContainingItsFrequency) {
    SpectrumAnalyzer analyzer(kRate);
    const auto tone = makeSine(1000.0, {1.0}, kFft);
    analyzer.push(tone.data(), kFft, 1);
    const auto& bars = analyzer.update();

    const auto& centres = analyzer.bandCenterFrequencies();
    const std::size_t peak = loudestBand(bars);
    // One band spans a factor of (16000/40)^(1/64) ~ 1.10 in frequency.
    EXPECT_NEAR(std::log(centres[peak]), std::log(1000.0), std::log(1.10));
    EXPECT_GT(bars[peak], 0.95f);
}

TEST(SpectrumAnalyzerTest, LevelIsCalibratedInDecibels) {
    // A bin-centred sine (no scalloping loss) of amplitude 0.1 is exactly
    // -20 dB, which maps to (80-20)/80 = 0.75 on the default -80 dB floor.
    SpectrumAnalyzer analyzer(kRate);
    const double frequency = 44.0 * kBinHz;
    const auto tone = makeSine(frequency, {0.1}, kFft);
    analyzer.push(tone.data(), kFft, 1);
    const auto& bars = analyzer.update();
    EXPECT_NEAR(bars[loudestBand(bars)], 0.75f, 0.01f);
}

TEST(SpectrumAnalyzerTest, SilenceGivesEmptyBars) {
    SpectrumAnalyzer analyzer(kRate);
    const std::vector<float> silence(kFft, 0.0f);
    analyzer.push(silence.data(), kFft, 1);
    for (float level : analyzer.update()) {
        EXPECT_EQ(level, 0.0f);
    }
}

TEST(SpectrumAnalyzerTest, TwoTonesLightTwoSeparateBandsAndNothingBetween) {
    SpectrumAnalyzer analyzer(kRate);
    const auto low = makeSine(200.0, {0.5}, kFft);
    const auto high = makeSine(5000.0, {0.5}, kFft);
    std::vector<float> mix(kFft);
    for (std::size_t i = 0; i < kFft; ++i) {
        mix[i] = low[i] + high[i];
    }
    analyzer.push(mix.data(), kFft, 1);
    const auto& bars = analyzer.update();
    const auto& centres = analyzer.bandCenterFrequencies();

    auto levelNear = [&](double hz) {
        float best = 0.0f;
        for (std::size_t i = 0; i < centres.size(); ++i) {
            if (std::abs(std::log(centres[i] / hz)) < std::log(1.12)) {
                best = std::max(best, bars[i]);
            }
        }
        return best;
    };
    EXPECT_GT(levelNear(200.0), 0.8f);
    EXPECT_GT(levelNear(5000.0), 0.8f);
    EXPECT_LT(levelNear(1000.0), 0.4f);
}

TEST(SpectrumAnalyzerTest, StereoInputIsAveragedToMono) {
    // Tone in the left channel only -> mono amplitude 0.5 -> -6.02 dB
    // -> 1 - 6.02/80 = 0.925.
    SpectrumAnalyzer analyzer(kRate);
    const auto tone = makeSine(44.0 * kBinHz, {1.0, 0.0}, kFft);
    analyzer.push(tone.data(), kFft, 2);
    const auto& bars = analyzer.update();
    EXPECT_NEAR(bars[loudestBand(bars)], 0.925f, 0.01f);
}

TEST(SpectrumAnalyzerTest, BarsFallGraduallyAfterTheSoundStops) {
    SpectrumAnalyzer analyzer(kRate);
    const auto tone = makeSine(1000.0, {1.0}, kFft);
    analyzer.push(tone.data(), kFft, 1);
    const std::size_t peak = loudestBand(analyzer.update());
    const float loud = analyzer.update()[peak];

    const std::vector<float> silence(kFft, 0.0f);
    analyzer.push(silence.data(), kFft, 1);  // window now holds only silence
    const float afterOne = analyzer.update()[peak];
    const float afterTwo = analyzer.update()[peak];

    EXPECT_NEAR(afterOne, loud * 0.85f, 0.02f);   // decays by the factor, not instantly
    EXPECT_LT(afterTwo, afterOne);
    EXPECT_GT(afterTwo, 0.0f);

    for (int i = 0; i < 200; ++i) {
        analyzer.update();
    }
    EXPECT_LT(analyzer.update()[peak], 0.001f);
}

TEST(SpectrumAnalyzerTest, OldSamplesScrollOutOfTheWindow) {
    SpectrumOptions options;
    options.decay = 0.0;  // no smoothing, so we see the raw window
    SpectrumAnalyzer analyzer(kRate, options);

    const auto tone = makeSine(1000.0, {1.0}, kFft);
    analyzer.push(tone.data(), kFft, 1);
    EXPECT_GT(analyzer.update()[loudestBand(analyzer.update())], 0.9f);

    const std::vector<float> silence(kFft * 3, 0.0f);  // more than a full window
    analyzer.push(silence.data(), silence.size(), 1);
    for (float level : analyzer.update()) {
        EXPECT_EQ(level, 0.0f);
    }
}

TEST(SpectrumAnalyzerTest, ShortPushesAccumulateIntoTheWindow) {
    SpectrumOptions options;
    options.decay = 0.0;
    SpectrumAnalyzer chunked(kRate, options);
    SpectrumAnalyzer whole(kRate, options);

    const auto tone = makeSine(1000.0, {0.8}, kFft);
    whole.push(tone.data(), kFft, 1);
    for (std::size_t i = 0; i < kFft; i += 100) {
        chunked.push(tone.data() + i, std::min<std::size_t>(100, kFft - i), 1);
    }
    EXPECT_EQ(chunked.update(), whole.update());
}

TEST(SpectrumAnalyzerTest, BandCentresAscendAndStayInsideTheConfiguredRange) {
    SpectrumAnalyzer analyzer(kRate);
    const auto& centres = analyzer.bandCenterFrequencies();
    ASSERT_EQ(centres.size(), 64u);
    for (std::size_t i = 1; i < centres.size(); ++i) {
        EXPECT_GT(centres[i], centres[i - 1]);
    }
    EXPECT_GT(centres.front(), 40.0);
    EXPECT_LT(centres.back(), 16000.0);
}

TEST(SpectrumAnalyzerTest, ResetClearsEverything) {
    SpectrumAnalyzer analyzer(kRate);
    const auto tone = makeSine(1000.0, {1.0}, kFft);
    analyzer.push(tone.data(), kFft, 1);
    analyzer.update();
    analyzer.reset();
    for (float level : analyzer.update()) {
        EXPECT_EQ(level, 0.0f);
    }
}
