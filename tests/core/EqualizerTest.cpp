#include "Lyric/core/Equalizer.hpp"
#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <vector>

using lyric::core::Equalizer;

TEST(EqualizerTest, AllBandsAtZeroDbIsIdentity) {
    // At 0 dB gain, a peaking filter's math reduces to an exact identity
    // (numerator and denominator coefficients become equal) - so this is a
    // precise test, not just "approximately unchanged".
    Equalizer eq;
    eq.prepare(48000.0, 2); // stereo; all bands default to 0 dB

    std::vector<float> samples(40);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        samples[i] = std::sin(static_cast<float>(i) * 0.3f);
    }
    const std::vector<float> original = samples;

    eq.process(samples.data(), static_cast<int>(samples.size() / 2)); // 2 channels

    for (std::size_t i = 0; i < samples.size(); ++i) {
        EXPECT_NEAR(samples[i], original[i], 1e-4f);
    }
}

TEST(EqualizerTest, SetBandGainIsReadableBack) {
    Equalizer eq;
    eq.prepare(48000.0, 2);

    eq.setBandGain(0, 6.0);
    EXPECT_DOUBLE_EQ(eq.bandGain(0), 6.0);

    eq.setBandGain(5, -3.5);
    EXPECT_DOUBLE_EQ(eq.bandGain(5), -3.5);
}

TEST(EqualizerTest, BandCenterFrequenciesAreStandardTenBandLayout) {
    Equalizer eq;
    eq.prepare(48000.0, 2);

    EXPECT_DOUBLE_EQ(eq.bandCenterFrequency(0), 31.0);
    EXPECT_DOUBLE_EQ(eq.bandCenterFrequency(5), 1000.0);
    EXPECT_DOUBLE_EQ(eq.bandCenterFrequency(9), 16000.0);
}

TEST(EqualizerTest, BoostedBandIncreasesEnergyAtItsFrequency) {
    // Feed a pure tone AT a band's center frequency, boost that band
    // heavily, and confirm the output amplitude actually grew. This is the
    // "does the EQ actually do something" sanity check, complementing the
    // identity test above (which only proves it does nothing at 0 dB).
    Equalizer eq;
    const double sampleRate = 48000.0;
    eq.prepare(sampleRate, 1); // mono - simpler to reason about

    const int bandIndex = 5; // 1000 Hz band
    eq.setBandGain(bandIndex, 12.0); // +12 dB boost

    const double freq = eq.bandCenterFrequency(bandIndex);
    const int sampleCount = 2000; // let the filter settle well past its transient

    std::vector<float> samples(sampleCount);
    for (int i = 0; i < sampleCount; ++i) {
        samples[i] = static_cast<float>(std::sin(2.0 * std::numbers::pi * freq * i / sampleRate));
    }
    const std::vector<float> original = samples;

    eq.process(samples.data(), sampleCount);

    auto rms = [](const std::vector<float>& v, int start) {
        double sumSq = 0.0;
        for (std::size_t i = static_cast<std::size_t>(start); i < v.size(); ++i) {
            sumSq += static_cast<double>(v[i]) * v[i];
        }
        return std::sqrt(sumSq / static_cast<double>(v.size() - static_cast<std::size_t>(start)));
    };

    const int settleSamples = sampleCount / 2; // skip the filter's settling transient
    const double originalRms = rms(original, settleSamples);
    const double processedRms = rms(samples, settleSamples);

    EXPECT_GT(processedRms, originalRms * 1.5); // should be meaningfully louder
}
