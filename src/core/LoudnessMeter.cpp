#include "Lyric/core/LoudnessMeter.hpp"

#include "Lyric/core/AudioDecoder.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>

namespace lyric::core {

namespace {

// The BS.1770 "-0.691" offset calibrates the scale so that a 997 Hz sine
// at -23 dBFS peak, identical in both stereo channels, reads exactly
// -23.0 LUFS (the K-weighting adds ~+0.69 dB at that frequency, which this
// constant cancels).
constexpr double kLoudnessOffset = -0.691;
constexpr double kAbsoluteGateLufs = -70.0;
constexpr double kRelativeGateLu = -10.0;

double powerToLufs(double power) {
    return kLoudnessOffset + 10.0 * std::log10(power);
}

double lufsToPower(double lufs) {
    return std::pow(10.0, (lufs - kLoudnessOffset) / 10.0);
}

} // namespace

LoudnessMeter::LoudnessMeter(int sampleRate, int channelCount)
    : channelCount_(channelCount),
      subBlockFrames_(static_cast<std::size_t>(sampleRate / 10)) {
    constexpr double pi = std::numbers::pi;

    // Stage 1: high-frequency shelf (~+4 dB above 2 kHz) - models the
    // acoustic effect of the head. Filter parameters from BS.1770, with the
    // coefficients derived for any sample rate (the standard only tabulates
    // 48 kHz).
    {
        const double f0 = 1681.974450955533;
        const double gainDb = 3.999843853973347;
        const double q = 0.7071752369554196;
        const double k = std::tan(pi * f0 / sampleRate);
        const double vh = std::pow(10.0, gainDb / 20.0);
        const double vb = std::pow(vh, 0.4996667741545416);
        const double a0 = 1.0 + k / q + k * k;
        shelf_.b0 = (vh + vb * k / q + k * k) / a0;
        shelf_.b1 = 2.0 * (k * k - vh) / a0;
        shelf_.b2 = (vh - vb * k / q + k * k) / a0;
        shelf_.a1 = 2.0 * (k * k - 1.0) / a0;
        shelf_.a2 = (1.0 - k / q + k * k) / a0;
    }

    // Stage 2: "RLB" high-pass (~38 Hz) - de-emphasises deep bass.
    {
        const double f0 = 38.13547087602444;
        const double q = 0.5003270373238773;
        const double k = std::tan(pi * f0 / sampleRate);
        const double a0 = 1.0 + k / q + k * k;
        highpass_.b0 = 1.0;
        highpass_.b1 = -2.0;
        highpass_.b2 = 1.0;
        highpass_.a1 = 2.0 * (k * k - 1.0) / a0;
        highpass_.a2 = (1.0 - k / q + k * k) / a0;
    }

    channelWeights_.assign(static_cast<std::size_t>(channelCount), 1.0);
    if (channelCount == 6) {
        channelWeights_ = {1.0, 1.0, 1.0, 0.0, 1.41, 1.41};
    }

    states_.resize(static_cast<std::size_t>(channelCount));
}

double LoudnessMeter::runBiquad(const Coefficients& c, std::array<double, 2>& z, double x) {
    // Transposed direct form II: numerically well-behaved for audio.
    const double y = c.b0 * x + z[0];
    z[0] = c.b1 * x - c.a1 * y + z[1];
    z[1] = c.b2 * x - c.a2 * y;
    return y;
}

void LoudnessMeter::process(const float* interleaved, std::size_t frameCount) {
    const auto channels = static_cast<std::size_t>(channelCount_);

    for (std::size_t frame = 0; frame < frameCount; ++frame) {
        for (std::size_t ch = 0; ch < channels; ++ch) {
            ChannelState& state = states_[ch];
            const double x = interleaved[frame * channels + ch];
            const double weighted = runBiquad(highpass_, state.highpass,
                                              runBiquad(shelf_, state.shelf, x));
            subBlockEnergy_ += channelWeights_[ch] * weighted * weighted;
        }

        if (++framesInSubBlock_ == subBlockFrames_) {
            subBlockPowers_.push_back(subBlockEnergy_ / static_cast<double>(subBlockFrames_));
            recentSubBlocks_[subBlocksSeen_ % 4] = subBlockEnergy_;
            ++subBlocksSeen_;
            subBlockEnergy_ = 0.0;
            framesInSubBlock_ = 0;

            if (subBlocksSeen_ >= 4) {
                const double total = recentSubBlocks_[0] + recentSubBlocks_[1] +
                                     recentSubBlocks_[2] + recentSubBlocks_[3];
                blockPowers_.push_back(total / (4.0 * static_cast<double>(subBlockFrames_)));
            }
        }
    }
}

std::optional<double> LoudnessMeter::integratedLoudness() const {
    // Gate 1 (absolute): drop blocks quieter than -70 LUFS.
    const double absoluteThreshold = lufsToPower(kAbsoluteGateLufs);
    double sum = 0.0;
    std::size_t count = 0;
    for (double power : blockPowers_) {
        if (power > absoluteThreshold) {
            sum += power;
            ++count;
        }
    }
    if (count == 0) {
        return std::nullopt;
    }

    // Gate 2 (relative): drop blocks more than 10 LU below the average of
    // what survived gate 1.
    const double relativeThreshold =
        lufsToPower(powerToLufs(sum / static_cast<double>(count)) + kRelativeGateLu);
    double gatedSum = 0.0;
    std::size_t gatedCount = 0;
    for (double power : blockPowers_) {
        if (power > absoluteThreshold && power > relativeThreshold) {
            gatedSum += power;
            ++gatedCount;
        }
    }
    if (gatedCount == 0) {
        return std::nullopt;
    }
    return powerToLufs(gatedSum / static_cast<double>(gatedCount));
}

std::optional<double> LoudnessMeter::loudnessRange() const {
    constexpr std::size_t kWindow = 30;  // 3 s of 100 ms sub-blocks
    if (subBlockPowers_.size() < kWindow) {
        return std::nullopt;
    }
    // Short-term loudness, one value per 100 ms hop.
    std::vector<double> powers;
    powers.reserve(subBlockPowers_.size() - kWindow + 1);
    double running = 0.0;
    for (std::size_t i = 0; i < subBlockPowers_.size(); ++i) {
        running += subBlockPowers_[i];
        if (i >= kWindow) {
            running -= subBlockPowers_[i - kWindow];
        }
        if (i + 1 >= kWindow) {
            powers.push_back(running / static_cast<double>(kWindow));
        }
    }
    const double absolute = lufsToPower(kAbsoluteGateLufs);
    double sum = 0.0;
    std::size_t count = 0;
    for (double p : powers) {
        if (p > absolute) {
            sum += p;
            ++count;
        }
    }
    if (count == 0) {
        return std::nullopt;
    }
    const double relative = lufsToPower(powerToLufs(sum / static_cast<double>(count)) - 20.0);
    std::vector<double> lufs;
    for (double p : powers) {
        if (p > absolute && p > relative) {
            lufs.push_back(powerToLufs(p));
        }
    }
    if (lufs.size() < 2) {
        return 0.0;
    }
    std::sort(lufs.begin(), lufs.end());
    const auto at = [&](double q) {
        const double pos = q * static_cast<double>(lufs.size() - 1);
        const std::size_t lo = static_cast<std::size_t>(pos);
        const std::size_t hi = std::min(lo + 1, lufs.size() - 1);
        return lufs[lo] + (lufs[hi] - lufs[lo]) * (pos - static_cast<double>(lo));
    };
    return std::max(0.0, at(0.95) - at(0.10));
}

void LoudnessMeter::reset() {
    for (ChannelState& state : states_) {
        state = ChannelState{};
    }
    framesInSubBlock_ = 0;
    subBlockEnergy_ = 0.0;
    recentSubBlocks_.fill(0.0);
    subBlocksSeen_ = 0;
    blockPowers_.clear();
    subBlockPowers_.clear();
}

double loudnessGainDb(double measuredLufs, double targetLufs) {
    return targetLufs - measuredLufs;
}

double dbToLinear(double db) {
    return std::pow(10.0, db / 20.0);
}

std::optional<double> measureFileLoudness(const std::string& path) {
    if (AudioDecoder::isRemote(path)) {
        return std::nullopt;  // a streamed song is not fetched a second time just to measure it
    }
    AudioDecoder decoder;
    AudioDecoder::StreamInfo info;
    std::unique_ptr<LoudnessMeter> meter;

    // The decoder fills `info` as soon as the file opens, BEFORE the first
    // callback - so the meter can be created lazily on the first block,
    // once the real sample rate and channel count are known.
    const bool ok = decoder.decode(path, info, [&](const float* samples, int frames) {
        if (!meter) {
            meter = std::make_unique<LoudnessMeter>(info.sampleRate, info.channelCount);
        }
        meter->process(samples, static_cast<std::size_t>(frames));
    });

    if (!ok || !meter) {
        return std::nullopt;
    }
    return meter->integratedLoudness();
}

} // namespace lyric::core
