#pragma once

#include "Lyric/core/BS2B.hpp"
#include "Lyric/core/BassProcessor.hpp"
#include "Lyric/core/Equalizer.hpp"
#include "Lyric/core/GainAutomation.hpp"
#include "Lyric/core/HeadroomManager.hpp"
#include "Lyric/core/PeakLimiter.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace lyric::core {

/// What the DSP chain reports (for the diagnostics page and tests).
struct DspTelemetry {
    double limiterReductionDb = 0.0;     ///< gain reduction right now
    double maxLimiterReductionDb = 0.0;  ///< deepest since the previous sample()
    double outputPeakDbfs = -120.0;      ///< highest output sample since the previous sample()
    double limiterCeilingDb = -1.0;
    bool limiterEnabled = true;
    std::uint64_t limitedFrames = 0;     ///< frames the limiter had to turn down, ever
    std::uint64_t guardActivations = 0;  ///< times the last-resort clamp/NaN guard fired: a DSP fault, not routine
    double preampDb = 0.0;               ///< headroom attenuation currently applied
    double eqBoostDb = 0.0;
    double bassBoostDb = 0.0;
    double totalBoostDb = 0.0;
    double abMatchGainDb = 0.0;
    bool eqActive = false;
    bool bassActive = false;
    bool crossfeedActive = false;
    std::size_t latencyFrames = 0;       ///< what the limiter's lookahead adds
};

/// The tone and safety stages, run on whole blocks by the engine thread:
///
///     [song gain, mixing: engine] -> preamp (headroom) -> equalizer -> bass -> crossfeed -> [plugins: engine]
///         -> mono -> true-peak limiter -> last-resort guard
///
/// Setters may be called from any thread (atomics); everything audible is smoothed (EQ and bass glide, the
/// preamp slews), and filters are only redesigned between blocks on the audio thread, never inside a sample loop.
class PlaybackDsp {
public:
    void prepare(double sampleRate, int channelCount);

    // ---- control (any thread) ----
    void setEqBandGain(int band, double gainDb);
    void setBass(const BassSettings& settings);
    /// Hears the processing OFF at a matched loudness (A) or ON (B).
    void setBassCompareOff(bool off);
    void setAutoHeadroom(bool on) { autoHeadroom_.store(on, std::memory_order_relaxed); }
    bool autoHeadroom() const { return autoHeadroom_.load(std::memory_order_relaxed); }
    void setCrossfeed(bool enabled, BS2B::Preset preset);
    void setMono(bool on) { mono_.store(on, std::memory_order_relaxed); }
    void setLimiter(bool enabled, double ceilingDbfs);

    // ---- audio thread ----
    /// Preamp, equalizer, bass, crossfeed.
    void processTone(float* interleaved, int frames);
    /// Mono fold-down, limiter, guard.
    void processSafety(float* interleaved, int frames);
    /// After a seek or flush: forget audio history (filter memory and the limiter's delay line).
    void resetHistory();
    /// The limiter delays audio by this many frames; at the very end of the queue push this many silent frames
    /// through processSafety() to let the tail out.
    std::size_t latencyFrames() const { return limiter_.latencyFrames(); }
    /// The limiter's delay line starts empty, so the first latencyFrames() frames it outputs are silence. The caller
    /// drops them (this returns how many of `frames` to drop from the front of the block just processed), which
    /// keeps the audio exactly in step with the song positions and the output length exact.
    std::size_t takeLeadingSkip(std::size_t frames) {
        const std::size_t n = std::min(frames, leadingSkip_);
        leadingSkip_ -= n;
        return n;
    }

    DspTelemetry sample();

private:
    void stepEq(int frames);
    void refreshHeadroom(bool detailed);

    double sampleRate_ = 48000.0;
    int channels_ = 2;
    bool prepared_ = false;

    Equalizer eq_;
    BassProcessor bass_;
    BS2B bs2b_;
    PeakLimiter limiter_;
    GainRamp preamp_{240.0};
    GainRamp match_{60.0};

    std::array<std::atomic<double>, Equalizer::kBandCount> eqTarget_{};
    std::atomic<std::uint32_t> eqDirty_{0};
    std::array<double, Equalizer::kBandCount> eqCurrent_{};
    bool eqMoving_ = false;
    bool coefficientsChanged_ = true;

    std::atomic<bool> autoHeadroom_{false};
    std::atomic<bool> mono_{false};
    std::atomic<bool> crossfeedOn_{false};
    std::atomic<int> crossfeedPreset_{1};
    std::atomic<int> crossfeedRequest_{-1};
    std::atomic<bool> compareOff_{false};
    std::atomic<bool> limiterOn_{true};
    std::atomic<double> ceiling_{-1.0};
    std::atomic<std::uint32_t> limiterGeneration_{0};
    std::uint32_t seenLimiterGeneration_ = 0;

    // Headroom bookkeeping (audio thread writes, telemetry reads).
    double boostDb_ = 0.0;
    std::atomic<double> eqBoostDbT_{0.0}, bassBoostDbT_{0.0}, totalBoostDbT_{0.0}, matchDbT_{0.0};
    std::atomic<double> preampT_{0.0};
    std::atomic<bool> eqActiveT_{false}, bassActiveT_{false};
    std::atomic<std::uint64_t> guard_{0};
    std::size_t leadingSkip_ = 0;
    double sampleRateForBass_ = 48000.0;
    BassSettings bassSettings_;
    std::mutex bassMutex_;
};

}  // namespace lyric::core
