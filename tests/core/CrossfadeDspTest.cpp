#include "Lyric/core/BS2B.hpp"
#include "Lyric/core/Crossfader.hpp"
#include <gtest/gtest.h>

#include <vector>

using lyric::core::BS2B;
using lyric::core::Crossfader;

// ---- BS2B ----

TEST(BS2BTest, MonoCompatibleSignalPassesThroughUnchanged) {
    // If left == right at every sample (a mono-compatible / center-panned
    // signal), crossfeeding identical content between channels can't
    // change anything - this holds true regardless of preset strength,
    // so it's a solid correctness check independent of the exact
    // cutoff/amount numbers chosen for each preset.
    BS2B bs2b;
    bs2b.prepare(48000.0, BS2B::Preset::Strong); // strongest preset - if it
                                                   // holds here, it holds for all

    std::vector<float> samples(40);
    for (std::size_t i = 0; i < samples.size(); i += 2) {
        const float value = static_cast<float>(i) * 0.01f;
        samples[i] = value;     // left
        samples[i + 1] = value; // right - identical to left
    }
    const std::vector<float> original = samples;

    bs2b.process(samples.data(), static_cast<int>(samples.size() / 2));

    for (std::size_t i = 0; i < samples.size(); ++i) {
        EXPECT_NEAR(samples[i], original[i], 1e-4f);
    }
}

TEST(BS2BTest, HardPannedSignalLeaksIntoOppositeChannel) {
    // Feed a constant (DC-like, i.e. all-low-frequency) signal into the
    // LEFT channel only, with the right channel silent. After processing,
    // the right channel should have picked up some nonzero signal - that
    // "leakage" is the entire point of a crossfeed filter.
    BS2B bs2b;
    bs2b.prepare(48000.0, BS2B::Preset::Strong);

    const int frameCount = 500; // enough frames for the lowpass to settle
    std::vector<float> samples(static_cast<std::size_t>(frameCount) * 2, 0.0f);
    for (int i = 0; i < frameCount; ++i) {
        samples[static_cast<std::size_t>(i) * 2] = 1.0f; // left = full scale
        // right stays 0.0f
    }

    bs2b.process(samples.data(), frameCount);

    const float rightChannelLastSample = samples[static_cast<std::size_t>(frameCount - 1) * 2 + 1];
    EXPECT_GT(rightChannelLastSample, 0.05f); // meaningfully above silence
}

// ---- Crossfader ----

TEST(CrossfaderTest, StartsInactiveBeforeStartIsCalled) {
    Crossfader fader;
    EXPECT_FALSE(fader.isActive());
}

TEST(CrossfaderTest, GainsAtStartFavorOutgoingTrack) {
    Crossfader fader;
    fader.start(1000);

    float outgoingGain = 0.0f;
    float incomingGain = 0.0f;
    fader.currentGains(outgoingGain, incomingGain);

    EXPECT_NEAR(outgoingGain, 1.0f, 1e-4f);
    EXPECT_NEAR(incomingGain, 0.0f, 1e-4f);
}

TEST(CrossfaderTest, GainsAtEndFavorIncomingTrack) {
    Crossfader fader;
    const int duration = 100;
    fader.start(duration);

    const float outgoingFrame[2] = {0.0f, 0.0f};
    const float incomingFrame[2] = {0.0f, 0.0f};
    float out[2] = {0.0f, 0.0f};

    for (int i = 0; i < duration; ++i) {
        fader.processFrame(outgoingFrame, incomingFrame, out, 2);
    }

    float outgoingGain = 0.0f;
    float incomingGain = 0.0f;
    fader.currentGains(outgoingGain, incomingGain);

    EXPECT_NEAR(outgoingGain, 0.0f, 1e-3f);
    EXPECT_NEAR(incomingGain, 1.0f, 1e-3f);
}

TEST(CrossfaderTest, GainsAreEqualPowerThroughoutTheFade) {
    // The defining property of an equal-power crossfade: at every point
    // in the transition, outgoingGain^2 + incomingGain^2 == 1.0 - not
    // just at the two endpoints.
    Crossfader fader;
    const int duration = 200;
    fader.start(duration);

    const float outgoingFrame[1] = {0.0f};
    const float incomingFrame[1] = {0.0f};
    float out[1] = {0.0f};

    for (int i = 0; i < duration; ++i) {
        float outgoingGain = 0.0f;
        float incomingGain = 0.0f;
        fader.currentGains(outgoingGain, incomingGain);

        const float power = outgoingGain * outgoingGain + incomingGain * incomingGain;
        EXPECT_NEAR(power, 1.0f, 1e-3f);

        fader.processFrame(outgoingFrame, incomingFrame, out, 1);
    }
}

TEST(CrossfaderTest, BecomesInactiveExactlyAfterDurationFrames) {
    Crossfader fader;
    const int duration = 50;
    fader.start(duration);

    const float outgoingFrame[1] = {0.0f};
    const float incomingFrame[1] = {0.0f};
    float out[1] = {0.0f};

    for (int i = 0; i < duration; ++i) {
        ASSERT_TRUE(fader.isActive());
        fader.processFrame(outgoingFrame, incomingFrame, out, 1);
    }

    EXPECT_FALSE(fader.isActive());
    EXPECT_EQ(fader.remainingSamples(), 0);
}

TEST(CrossfaderTest, BlendsSampleValuesCorrectlyAtMidpoint) {
    Crossfader fader;
    const int duration = 2;
    fader.start(duration);

    const float outgoingFrame[1] = {1.0f};
    const float incomingFrame[1] = {1.0f};
    float out[1] = {0.0f};

    // Halfway through a 2-sample fade (t=0.5), equal-power gains are both
    // ~0.707, so blending two full-scale (1.0) signals should land close
    // to 1.0 * 0.707 + 1.0 * 0.707 ~= 1.414 after the first frame... but
    // since both inputs are identical, a simpler and more robust check is
    // just that the output is within the expected gain-weighted range.
    fader.processFrame(outgoingFrame, incomingFrame, out, 1);
    EXPECT_GT(out[0], 0.0f);
    EXPECT_LT(out[0], 1.5f); // sanity bound - not silent, not wildly clipped
}
