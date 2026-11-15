#include "Lyric/core/TruePeak.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lyric::core {

namespace {

// Blocks quieter than this (sample magnitude) cannot hide an inter-sample peak anywhere near full scale, so the
// interpolation is skipped for them: it only runs where it can matter, which is a small share of the samples.
constexpr float kGate = 0.2f;

using Phases = std::array<std::array<float, TruePeakFilter::kTaps>, 3>;

const Phases& phases() {
    static const Phases table = [] {
        Phases t{};
        constexpr double pi = std::numbers::pi;
        for (int p = 0; p < 3; ++p) {
            const double frac = static_cast<double>(p + 1) / 4.0;
            double sum = 0.0;
            for (int j = 0; j < TruePeakFilter::kTaps; ++j) {
                const double x = static_cast<double>(j - TruePeakFilter::kLead) - frac;  // distance from the target point
                const double sinc = std::abs(x) < 1e-12 ? 1.0 : std::sin(pi * x) / (pi * x);
                const double u = (x + 6.0) / 12.0;  // 0..1 across the window
                const double w = 0.35875 - 0.48829 * std::cos(2 * pi * u) + 0.14128 * std::cos(4 * pi * u) -
                                 0.01168 * std::cos(6 * pi * u);  // Blackman-Harris
                t[static_cast<std::size_t>(p)][static_cast<std::size_t>(j)] = static_cast<float>(sinc * w);
                sum += sinc * w;
            }
            for (int j = 0; j < TruePeakFilter::kTaps; ++j) {
                t[static_cast<std::size_t>(p)][static_cast<std::size_t>(j)] /= static_cast<float>(sum);  // unity at DC
            }
        }
        return t;
    }();
    return table;
}

}  // namespace

float TruePeakFilter::peakBetween(const float* window) {
    const Phases& table = phases();
    float best = 0.0f;
    for (const auto& phase : table) {
        float acc = 0.0f;
        for (int j = 0; j < kTaps; ++j) {
            acc += phase[static_cast<std::size_t>(j)] * window[j];
        }
        best = std::max(best, std::abs(acc));
    }
    return best;
}

TruePeakMeter::TruePeakMeter(int channels)
    : channels_(std::max(1, channels)),
      tail_(static_cast<std::size_t>(std::max(1, channels)), std::vector<float>(TruePeakFilter::kTaps - 1, 0.0f)) {}

void TruePeakMeter::process(const float* interleaved, std::size_t frames) {
    if (frames == 0) {
        return;
    }
    const std::size_t ch = static_cast<std::size_t>(channels_);
    constexpr std::size_t keep = TruePeakFilter::kTaps - 1;
    scratch_.resize(keep + frames);
    for (std::size_t c = 0; c < ch; ++c) {
        std::copy(tail_[c].begin(), tail_[c].end(), scratch_.begin());
        float* s = scratch_.data() + keep;
        for (std::size_t i = 0; i < frames; ++i) {
            const float v = interleaved[i * ch + c];
            s[i] = v;
            samplePeak_ = std::max(samplePeak_, static_cast<double>(std::abs(v)));
        }
        // Windows start at scratch[i]; the interval measured is between scratch[i+5] and scratch[i+6].
        for (std::size_t i = 0; i < frames; ++i) {
            const float a = std::abs(scratch_[i + TruePeakFilter::kLead]);
            const float b = std::abs(scratch_[i + TruePeakFilter::kLead + 1]);
            if (a < kGate && b < kGate) {
                continue;
            }
            truePeak_ = std::max(truePeak_, static_cast<double>(TruePeakFilter::peakBetween(scratch_.data() + i)));
        }
        std::copy(scratch_.end() - static_cast<std::ptrdiff_t>(keep), scratch_.end(), tail_[c].begin());
    }
}

void TruePeakMeter::finish() {
    const std::vector<float> zeros(static_cast<std::size_t>(TruePeakFilter::kLag) * static_cast<std::size_t>(channels_), 0.0f);
    process(zeros.data(), static_cast<std::size_t>(TruePeakFilter::kLag));
}

}  // namespace lyric::core
