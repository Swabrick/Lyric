#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace lyric::core {

inline double dbToLin(double db) { return std::pow(10.0, db / 20.0); }
inline double linToDb(double lin) { return 20.0 * std::log10(std::max(lin, 1e-12)); }

/// A gain that glides to its target instead of jumping: no clicks, no pumping. The glide is limited in dB per
/// second (so a big change takes a little longer than a small one) and is applied as a straight line across
/// each block. Audio thread only; no allocation.
class GainRamp {
public:
    /// `dbPerSecond` is how fast the gain may move.
    explicit GainRamp(double dbPerSecond = 60.0) : rate_(dbPerSecond) {}

    void setRate(double dbPerSecond) { rate_ = dbPerSecond; }
    void setTargetDb(double db) { targetDb_ = db; }
    double targetDb() const { return targetDb_; }
    double currentDb() const { return currentDb_; }
    /// Jump straight to a value (a new track starting, a reset).
    void snapTo(double db) { currentDb_ = targetDb_ = db; }
    bool settled() const { return currentDb_ == targetDb_; }
    bool isUnity() const { return currentDb_ == 0.0 && targetDb_ == 0.0; }

    /// Multiplies `frames` interleaved frames by the gain, moving it toward the target by one block's worth.
    void apply(float* data, int frames, int channels, double sampleRate) {
        if (frames <= 0) {
            return;
        }
        const double from = currentDb_;
        const double maxStep = rate_ * static_cast<double>(frames) / sampleRate;
        const double step = std::clamp(targetDb_ - currentDb_, -maxStep, maxStep);
        currentDb_ = std::abs(targetDb_ - currentDb_) <= maxStep ? targetDb_ : currentDb_ + step;
        if (from == 0.0 && currentDb_ == 0.0) {
            return;  // exactly unity before and after: leave the samples untouched (bit transparent)
        }
        const float g0 = static_cast<float>(dbToLin(from));
        const float g1 = static_cast<float>(dbToLin(currentDb_));
        if (g0 == g1) {
            for (std::ptrdiff_t i = 0, n = static_cast<std::ptrdiff_t>(frames) * channels; i < n; ++i) {
                data[i] *= g0;
            }
            return;
        }
        const float inc = (g1 - g0) / static_cast<float>(frames);
        float g = g0;
        for (int f = 0; f < frames; ++f) {
            g += inc;
            for (int ch = 0; ch < channels; ++ch) {
                data[static_cast<std::ptrdiff_t>(f) * channels + ch] *= g;
            }
        }
    }

private:
    double rate_;
    double currentDb_ = 0.0;
    double targetDb_ = 0.0;
};

}  // namespace lyric::core
