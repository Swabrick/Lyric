#include "Lyric/core/Equalizer.hpp"
#include "support/SyntheticMusic.hpp"
#include <gtest/gtest.h>

#include <cmath>
#include <vector>

using lyric::core::Equalizer;

namespace {

bool allFiniteAndBounded(const std::vector<float>& samples, float bound) {
    for (float s : samples) {
        if (!std::isfinite(s) || std::abs(s) > bound) {
            return false;
        }
    }
    return true;
}

} // namespace

// Regression test: at low sample rates the 8 kHz and 16 kHz bands lie above
// the Nyquist frequency, which made their filters unstable and turned the
// whole output into NaN (silence).
TEST(EqualizerLowSampleRateTest, StaysStableAtLowSampleRates) {
    for (double rate : {8000.0, 11025.0, 16000.0, 22050.0}) {
        Equalizer eq;
        eq.prepare(rate, 1);
        std::vector<float> signal = lyric::testing::makeDrumTrack(120.0, 0.3, 10.0, rate, true);
        eq.process(signal.data(), static_cast<int>(signal.size()));
        EXPECT_TRUE(allFiniteAndBounded(signal, 2.0f)) << rate;
    }
}

TEST(EqualizerLowSampleRateTest, BoostingATooHighBandIsHarmlessAtLowSampleRates) {
    Equalizer eq;
    eq.prepare(11025.0, 1);
    eq.setBandGain(9, 12.0);   // 16 kHz: above Nyquist at this rate -> bypassed
    eq.setBandGain(8, 12.0);   // 8 kHz: also above 0.45 x rate
    std::vector<float> signal = lyric::testing::makeDrumTrack(120.0, 0.3, 10.0, 11025.0);
    const std::vector<float> original = signal;
    eq.process(signal.data(), static_cast<int>(signal.size()));
    EXPECT_TRUE(allFiniteAndBounded(signal, 2.0f));

    // Nothing else was adjusted, so the audio comes out as it went in (to
    // within floating-point rounding of the other, flat bands).
    ASSERT_EQ(signal.size(), original.size());
    float worst = 0.0f;
    for (std::size_t i = 0; i < signal.size(); ++i) {
        worst = std::max(worst, std::abs(signal[i] - original[i]));
    }
    EXPECT_LT(worst, 1e-4f);
}

TEST(EqualizerLowSampleRateTest, StillAdjustsBandsThatDoFit) {
    Equalizer eq;
    eq.prepare(11025.0, 1);
    eq.setBandGain(5, 12.0);   // 1 kHz fits fine at 11 kHz
    std::vector<float> tone(11025, 0.0f);
    for (std::size_t i = 0; i < tone.size(); ++i) {
        tone[i] = 0.1f * static_cast<float>(std::sin(2.0 * 3.14159265358979 * 1000.0 * static_cast<double>(i) / 11025.0));
    }
    eq.process(tone.data(), static_cast<int>(tone.size()));
    float peak = 0.0f;
    for (std::size_t i = 5000; i < tone.size(); ++i) {
        peak = std::max(peak, std::abs(tone[i]));
    }
    EXPECT_GT(peak, 0.3f);   // +12 dB is x4: 0.1 -> ~0.4
}
