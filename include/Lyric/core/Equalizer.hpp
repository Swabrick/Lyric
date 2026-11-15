#pragma once

#include "Lyric/core/Biquad.hpp"

#include <array>
#include <cstddef>
#include <vector>

namespace lyric::core {

/// A 10-band peaking equalizer. Bands at 0 dB cost nothing (they are skipped), a fully flat equalizer leaves the
/// audio bit-for-bit untouched, and each remaining band is run over the whole block at once.
class Equalizer {
public:
    static constexpr int kBandCount = 10;

    /// Must be called before processing, and again if the sample rate or channel count changes.
    /// Resets all filter memory; keeps the band gains.
    void prepare(double sampleRate, int channelCount);

    /// Sets one band's gain and redesigns its filter (not real-time safe: call from the thread that processes,
    /// between blocks). The filter memory is kept, so a small change is click free.
    void setBandGain(int bandIndex, double gainDb);

    double bandGain(int bandIndex) const;
    double bandCenterFrequency(int bandIndex) const;

    /// Filters `sampleCount` interleaved frames in place.
    void process(float* interleaved, int sampleCount);

    /// True when every band is at 0 dB (process() then does nothing).
    bool isFlat() const;

    /// The current filter of a band (the identity while it is flat or cannot be represented at this sample rate).
    const BiquadCoeffs& bandCoefficients(int bandIndex) const { return coeffs_[static_cast<std::size_t>(bandIndex)]; }

private:
    void rebuildBand(int bandIndex);

    double sampleRate_ = 48000.0;
    int channelCount_ = 2;
    std::array<double, kBandCount> gainsDb_{};
    std::array<BiquadCoeffs, kBandCount> coeffs_{};
    // One state per (channel, band): IIR filters remember their past.
    std::vector<std::array<BiquadState, kBandCount>> states_;
};

}  // namespace lyric::core
