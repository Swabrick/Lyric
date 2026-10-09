#pragma once

#include <array>
#include <cstddef>
#include <vector>

namespace lyric::core {

/// A 10-band parametric (peaking/bell) equalizer, processing interleaved
/// multi-channel float32 audio in place. Each band is centered on a
/// standard ISO frequency (31Hz-16kHz) and independently adjustable in
/// gain (dB); bandwidth (Q) is fixed per band to a sensible default.
class Equalizer {
public:
    static constexpr int kBandCount = 10;

    /// Must be called before processing any audio, and again whenever the
    /// sample rate or channel count changes (e.g. a new track with a
    /// different format starts) - this resets all filter state.
    void prepare(double sampleRate, int channelCount);

    /// Sets band `bandIndex` (0-9, low to high) to `gainDb`. Safe to call
    /// between process() calls; not designed for concurrent/mid-block use
    /// from another thread.
    void setBandGain(int bandIndex, double gainDb);

    double bandGain(int bandIndex) const;
    double bandCenterFrequency(int bandIndex) const;

    /// Processes `sampleCount` interleaved frames in place. `sampleCount`
    /// is PER CHANNEL (matching AudioDecoder's convention) - the buffer
    /// holds sampleCount * channelCount floats.
    void process(float* interleaved, int sampleCount);

private:
    // A single second-order IIR filter section (Direct Form I) - the
    // building block for one EQ band on one channel. Kept private for now:
    // nothing outside Equalizer needs a standalone biquad yet. If BS2B or
    // another module needs one later, pulling this out into its own file
    // is a quick, low-risk refactor.
    struct BiquadState {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0;
        double a1 = 0.0, a2 = 0.0;
        double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;

        void setPeaking(double sampleRate, double centerFrequencyHz, double q, double gainDb);
        void setBypass();  // pass audio through unchanged
        void reset();
        float process(float input);
    };

    void rebuildBand(int bandIndex);

    double sampleRate_ = 48000.0;
    int channelCount_ = 2;
    std::array<double, kBandCount> gainsDb_{};

    // One BiquadState per (channel, band) pair - each channel needs its
    // own filter history, since IIR filters are stateful.
    std::vector<std::array<BiquadState, kBandCount>> channelFilters_;
};

} // namespace lyric::core
