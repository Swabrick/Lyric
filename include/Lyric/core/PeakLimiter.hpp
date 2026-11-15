#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace lyric::core {

struct LimiterSettings {
    double ceilingDbfs = -1.0;   ///< the level nothing may exceed (inter-sample peaks included)
    double lookaheadMs = 2.0;    ///< how far ahead it looks, i.e. how gently it can turn down
    double releaseMs = 120.0;    ///< how slowly the gain comes back
    bool truePeak = true;        ///< estimate inter-sample peaks (4x oversampling) instead of sample peaks only
};

/// A lookahead peak limiter with stereo-linked (all-channel-linked) gain, smooth gain reduction and a true-peak
/// detector. It delays the audio by latencyFrames() and, while no reduction is needed, passes it through
/// untouched (gain exactly 1.0).
///
/// How it stays click free: the gain it wants is the minimum over the lookahead window, then smoothed with a moving
/// average of the same length, so the gain slides down to meet a peak and arrives exactly when the peak does; the
/// release is a slow exponential, so it never pumps.
///
/// Audio thread only (process/reset/prepare); the telemetry getters may be called from anywhere. No allocation in
/// process().
class PeakLimiter {
public:
    void prepare(double sampleRate, int channels, const LimiterSettings& settings = {});

    /// Safe from the audio thread between blocks (does not reallocate).
    void setCeilingDb(double dbfs);
    void setEnabled(bool enabled) { enabled_ = enabled; }
    bool enabled() const { return enabled_; }

    /// Processes `frames` interleaved frames in place. The output is delayed by latencyFrames().
    void process(float* interleaved, std::size_t frames) noexcept;

    /// Forgets the audio and gain history (after a seek / flush).
    void reset();

    std::size_t latencyFrames() const { return delayFrames_; }

    // ---- telemetry (any thread) ----
    /// Gain reduction now, in dB (0 = none, positive numbers = how many dB are being taken off).
    double gainReductionDb() const { return grDb_.load(std::memory_order_relaxed); }
    /// The deepest reduction since the previous call.
    double takeMaxGainReductionDb() { return maxGrDb_.exchange(0.0, std::memory_order_relaxed); }
    /// Highest sample magnitude that left the limiter since the previous call.
    double takeOutputPeak() { return outPeak_.exchange(0.0, std::memory_order_relaxed); }
    std::uint64_t limitedFrames() const { return limitedFrames_.load(std::memory_order_relaxed); }

private:
    double sampleRate_ = 48000.0;
    int channels_ = 2;
    LimiterSettings settings_;
    double ceiling_ = 0.891;
    bool enabled_ = true;
    bool prepared_ = false;

    std::size_t lookahead_ = 96;   // L
    std::size_t detectLag_ = 6;    // frames of detector delay (true-peak interpolation needs the future)
    std::size_t delayFrames_ = 101;// L + detectLag - 1 (detection delay plus lookahead)
    double releaseCoef_ = 0.001;

    // Audio delay line (circular, delayFrames_ frames) and the position of the next input frame.
    std::vector<float> delay_;
    std::size_t writePos_ = 0;
    std::uint64_t inputCount_ = 0;

    // Sliding minimum of the wanted gain (monotonic deque).
    std::vector<float> dqValue_;
    std::vector<std::uint64_t> dqIndex_;
    std::size_t dqHead_ = 0, dqCount_ = 0;
    // Moving average of the sliding minimum.
    std::vector<float> avgRing_;
    std::size_t avgPos_ = 0;
    double avgSum_ = 0.0;

    double gain_ = 1.0;

    std::atomic<double> grDb_{0.0};
    std::atomic<double> maxGrDb_{0.0};
    std::atomic<double> outPeak_{0.0};
    std::atomic<std::uint64_t> limitedFrames_{0};
};

}  // namespace lyric::core
