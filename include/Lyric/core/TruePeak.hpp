#pragma once

#include <array>
#include <cstddef>
#include <vector>

namespace lyric::core {

/// Inter-sample ("true") peak estimation by 4x oversampling with a 12-tap-per-phase windowed-sinc interpolator
/// (the approach of ITU-R BS.1770 Annex 2). Two samples can both sit below full scale while the waveform that a
/// DAC reconstructs between them goes over it; this finds those.
struct TruePeakFilter {
    static constexpr int kTaps = 12;  ///< x[k-5] .. x[k+6]
    static constexpr int kLead = 5;   ///< taps before k
    static constexpr int kLag = 6;    ///< taps after k (so a result needs this many FUTURE samples)

    /// `window` points at x[k-5]; returns the largest magnitude among the three interpolated points that lie
    /// between x[k] and x[k+1].
    static float peakBetween(const float* window);
};

/// Measures the sample peak and the true peak of interleaved audio of any channel count. Used by track analysis.
class TruePeakMeter {
public:
    explicit TruePeakMeter(int channels);

    void process(const float* interleaved, std::size_t frames);
    /// Call once at the end so the last few samples' intervals are counted.
    void finish();

    double samplePeak() const { return samplePeak_; }
    /// The larger of the sample peak and the inter-sample peak.
    double truePeak() const { return truePeak_ > samplePeak_ ? truePeak_ : samplePeak_; }

private:
    int channels_;
    double samplePeak_ = 0.0;
    double truePeak_ = 0.0;
    std::vector<std::vector<float>> tail_;  // per channel: the last kTaps-1 samples
    std::vector<float> scratch_;
};

}  // namespace lyric::core
