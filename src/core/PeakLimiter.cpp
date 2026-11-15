#include "Lyric/core/PeakLimiter.hpp"

#include "Lyric/core/TruePeak.hpp"

#include <algorithm>
#include <cmath>

namespace lyric::core {

void PeakLimiter::prepare(double sampleRate, int channels, const LimiterSettings& settings) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    channels_ = std::max(1, channels);
    settings_ = settings;
    ceiling_ = std::pow(10.0, std::min(0.0, settings.ceilingDbfs) / 20.0);
    lookahead_ = std::max<std::size_t>(8, static_cast<std::size_t>(std::lround(settings.lookaheadMs * 0.001 * sampleRate_)));
    detectLag_ = settings.truePeak ? static_cast<std::size_t>(TruePeakFilter::kLag) : 0;
    delayFrames_ = lookahead_ + detectLag_ - 1;   // see the alignment note in process()
    releaseCoef_ = 1.0 - std::exp(-1.0 / std::max(1.0, settings.releaseMs * 0.001 * sampleRate_));

    delay_.assign(delayFrames_ * static_cast<std::size_t>(channels_), 0.0f);
    dqValue_.assign(lookahead_ + 2, 1.0f);
    dqIndex_.assign(lookahead_ + 2, 0);
    avgRing_.assign(lookahead_, 1.0f);
    prepared_ = true;
    reset();
}

void PeakLimiter::setCeilingDb(double dbfs) {
    ceiling_ = std::pow(10.0, std::clamp(dbfs, -24.0, 0.0) / 20.0);
}

void PeakLimiter::reset() {
    std::fill(delay_.begin(), delay_.end(), 0.0f);
    writePos_ = 0;
    inputCount_ = 0;
    dqHead_ = 0;
    dqCount_ = 0;
    std::fill(avgRing_.begin(), avgRing_.end(), 1.0f);
    avgPos_ = 0;
    avgSum_ = static_cast<double>(avgRing_.size());
    gain_ = 1.0;
    grDb_.store(0.0, std::memory_order_relaxed);
}

void PeakLimiter::process(float* data, std::size_t frames) noexcept {
    if (!prepared_) {
        return;
    }
    const std::size_t ch = static_cast<std::size_t>(channels_);
    const std::size_t slots = delayFrames_;           // frames in the circular delay line (the newest and the ones before it)
    const std::size_t dqCap = dqValue_.size();
    const std::size_t L = lookahead_;
    // The inter-sample estimate is an estimate (a 12-tap interpolator, and the gain itself moves between samples),
    // so with true-peak detection on the working ceiling sits 0.2 dB under the nominal one.
    const float ceiling = static_cast<float>(ceiling_) * (detectLag_ > 0 ? 0.977f : 1.0f);
    const float gate = ceiling * 0.5f;
    double blockMaxGr = 0.0;
    double blockPeak = 0.0;
    std::uint64_t limited = 0;
    float window[TruePeakFilter::kTaps];

    for (std::size_t n = 0; n < frames; ++n) {
        float* in = data + n * ch;

        // 1. Put the new frame into the delay line; what falls out of it is the frame to play now.
        float* slot = delay_.data() + writePos_ * ch;
        // (the slot being overwritten holds the frame from delayFrames_ ago: that is the one to output.
        // Alignment: the wanted gain of frame m is known at input time m + detectLag_, is spread over the last L
        // inputs by the sliding minimum and then averaged over L more, so the gain applied to frame m (output at
        // input time m + delayFrames_) is an average of values that all include frame m's own need.)
        float outFrame[8];
        const std::size_t chn = std::min<std::size_t>(ch, 8);
        for (std::size_t c = 0; c < chn; ++c) {
            outFrame[c] = slot[c];
            slot[c] = in[c];
        }
        const std::uint64_t t = inputCount_++;           // this input frame's index
        writePos_ = writePos_ + 1 == slots ? 0 : writePos_ + 1;

        // 2. How much gain does the frame detectLag_ ago need? (its inter-sample peaks too)
        float need = 1.0f;
        if (enabled_) {
            float peak = 0.0f;
            if (detectLag_ == 0) {
                for (std::size_t c = 0; c < chn; ++c) peak = std::max(peak, std::abs(in[c]));
            } else if (t >= detectLag_) {
                // k = t - detectLag_ ; the frame at index i lives in slot (i mod slots). The newest is at writePos_-1.
                const std::uint64_t k = t - detectLag_;
                auto frameSlot = [&](std::uint64_t index) {
                    return static_cast<std::size_t>(index % slots);
                };
                for (std::size_t c = 0; c < chn; ++c) {
                    const float a = std::abs(delay_[frameSlot(k) * ch + c]);
                    const float b = std::abs(delay_[frameSlot(k + 1) * ch + c]);
                    float p = a;
                    if (std::max(a, b) >= gate && k >= static_cast<std::uint64_t>(TruePeakFilter::kLead)) {
                        // Gather x[k-5] .. x[k+6] (k+6 = t, the frame just written).
                        for (int j = 0; j < TruePeakFilter::kTaps; ++j) {
                            window[j] = delay_[frameSlot(k - TruePeakFilter::kLead + static_cast<std::uint64_t>(j)) * ch + c];
                        }
                        p = std::max(p, TruePeakFilter::peakBetween(window));
                    }
                    peak = std::max(peak, p);
                }
            }
            if (peak > ceiling) {
                need = ceiling / peak;
            }
        }

        // 3. Sliding minimum over the last L wanted gains.
        while (dqCount_ > 0) {
            const std::size_t back = (dqHead_ + dqCount_ - 1) % dqCap;
            if (dqValue_[back] >= need) {
                --dqCount_;
            } else {
                break;
            }
        }
        {
            const std::size_t pos = (dqHead_ + dqCount_) % dqCap;
            dqValue_[pos] = need;
            dqIndex_[pos] = t;
            ++dqCount_;
        }
        while (dqCount_ > 0 && dqIndex_[dqHead_] + L <= t) {
            dqHead_ = dqHead_ + 1 == dqCap ? 0 : dqHead_ + 1;
            --dqCount_;
        }
        const float minNeed = dqValue_[dqHead_];

        // 4. Moving average of that minimum: the slide down to the peak.
        avgSum_ += static_cast<double>(minNeed) - static_cast<double>(avgRing_[avgPos_]);
        avgRing_[avgPos_] = minNeed;
        avgPos_ = avgPos_ + 1 == avgRing_.size() ? 0 : avgPos_ + 1;
        const double target = std::min(1.0, avgSum_ / static_cast<double>(avgRing_.size()));

        // 5. Down at once (the average is already a smooth slide), up slowly.
        gain_ = target < gain_ ? target : gain_ + (target - gain_) * releaseCoef_;
        if (gain_ > 1.0) gain_ = 1.0;

        // 6. Apply to the delayed frame.
        const bool reducing = gain_ < 0.99999;
        const float g = static_cast<float>(gain_);
        for (std::size_t c = 0; c < chn; ++c) {
            const float y = reducing ? outFrame[c] * g : outFrame[c];
            in[c] = y;
            blockPeak = std::max(blockPeak, static_cast<double>(std::abs(y)));
        }
        if (reducing) {
            ++limited;
            blockMaxGr = std::max(blockMaxGr, -20.0 * std::log10(gain_));
        }
    }

    grDb_.store(gain_ < 1.0 ? -20.0 * std::log10(gain_) : 0.0, std::memory_order_relaxed);
    if (blockMaxGr > maxGrDb_.load(std::memory_order_relaxed)) {
        maxGrDb_.store(blockMaxGr, std::memory_order_relaxed);
    }
    if (blockPeak > outPeak_.load(std::memory_order_relaxed)) {
        outPeak_.store(blockPeak, std::memory_order_relaxed);
    }
    if (limited > 0) {
        limitedFrames_.fetch_add(limited, std::memory_order_relaxed);
    }
}

}  // namespace lyric::core
