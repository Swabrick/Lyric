#include "Lyric/core/PlaybackDsp.hpp"

#include <algorithm>
#include <cmath>

namespace lyric::core {

namespace {
constexpr double kEqRateDbPerSecond = 80.0;  // how fast an EQ band's gain may glide
}

void PlaybackDsp::prepare(double sampleRate, int channelCount) {
    sampleRate_ = sampleRate;
    channels_ = channelCount;
    eq_.prepare(sampleRate, channelCount);
    bass_.prepare(sampleRate, channelCount);
    if (channelCount == 2) {
        bs2b_.prepare(sampleRate);
    }
    LimiterSettings ls;
    ls.ceilingDbfs = ceiling_.load();
    limiter_.prepare(sampleRate, channelCount, ls);
    limiter_.setEnabled(limiterOn_.load());
    seenLimiterGeneration_ = limiterGeneration_.load();
    leadingSkip_ = limiter_.latencyFrames();

    // Re-apply the remembered EQ targets so a prepare() between runs keeps the user's curve, and re-design the
    // bass targets for the (possibly new) sample rate.
    for (int b = 0; b < Equalizer::kBandCount; ++b) {
        eqCurrent_[static_cast<std::size_t>(b)] = eqTarget_[static_cast<std::size_t>(b)].load();
        eq_.setBandGain(b, eqCurrent_[static_cast<std::size_t>(b)]);
    }
    {
        std::lock_guard<std::mutex> lock(bassMutex_);
        bass_.setTargets(designBass(bassSettings_, sampleRate));
    }
    preamp_.snapTo(0.0);
    match_.snapTo(0.0);
    boostDb_ = 0.0;
    coefficientsChanged_ = true;
    eqDirty_.store(0);
    prepared_ = true;
    refreshHeadroom(true);
    preamp_.snapTo(preamp_.targetDb());  // start at the right attenuation, not gliding from 0 on the first block
}

void PlaybackDsp::setEqBandGain(int band, double gainDb) {
    if (band < 0 || band >= Equalizer::kBandCount) {
        return;
    }
    eqTarget_[static_cast<std::size_t>(band)].store(std::clamp(gainDb, -24.0, 24.0), std::memory_order_relaxed);
    eqDirty_.fetch_or(1u << band, std::memory_order_release);
}

void PlaybackDsp::setBass(const BassSettings& settings) {
    std::lock_guard<std::mutex> lock(bassMutex_);
    bassSettings_ = sanitize(settings);
    bass_.setTargets(designBass(bassSettings_, sampleRate_));
}

void PlaybackDsp::setBassCompareOff(bool off) {
    compareOff_.store(off, std::memory_order_relaxed);
    bass_.setBypass(off);
}

void PlaybackDsp::setCrossfeed(bool enabled, BS2B::Preset preset) {
    crossfeedPreset_.store(static_cast<int>(preset), std::memory_order_relaxed);
    crossfeedRequest_.store(static_cast<int>(preset), std::memory_order_release);
    crossfeedOn_.store(enabled, std::memory_order_relaxed);
}

void PlaybackDsp::setLimiter(bool enabled, double ceilingDbfs) {
    limiterOn_.store(enabled, std::memory_order_relaxed);
    ceiling_.store(std::clamp(ceilingDbfs, -12.0, 0.0), std::memory_order_relaxed);
    limiterGeneration_.fetch_add(1, std::memory_order_release);
}

void PlaybackDsp::resetHistory() {
    limiter_.reset();
    leadingSkip_ = limiter_.latencyFrames();
}

void PlaybackDsp::stepEq(int frames) {
    const std::uint32_t dirty = eqDirty_.exchange(0, std::memory_order_acquire);
    const double maxStep = kEqRateDbPerSecond * static_cast<double>(frames) / sampleRate_;
    bool moving = false;
    for (int b = 0; b < Equalizer::kBandCount; ++b) {
        const auto i = static_cast<std::size_t>(b);
        if (dirty == 0 && !eqMoving_) {
            break;
        }
        const double target = eqTarget_[i].load(std::memory_order_relaxed);
        if (eqCurrent_[i] == target) {
            continue;
        }
        const double diff = target - eqCurrent_[i];
        eqCurrent_[i] = std::abs(diff) <= maxStep ? target : eqCurrent_[i] + (diff > 0 ? maxStep : -maxStep);
        eq_.setBandGain(b, eqCurrent_[i]);
        coefficientsChanged_ = true;
        moving = moving || eqCurrent_[i] != target;
    }
    eqMoving_ = moving;
}

void PlaybackDsp::refreshHeadroom(bool detailed) {
    std::array<BiquadCoeffs, Equalizer::kBandCount + BassProcessor::kStages> all{};
    std::array<BiquadCoeffs, Equalizer::kBandCount> eqOnly{};
    for (int b = 0; b < Equalizer::kBandCount; ++b) {
        eqOnly[static_cast<std::size_t>(b)] = eq_.bandCoefficients(b);
        all[static_cast<std::size_t>(b)] = eqOnly[static_cast<std::size_t>(b)];
    }
    const auto bassNow = bass_.coefficients();
    for (std::size_t i = 0; i < bassNow.size(); ++i) {
        all[static_cast<std::size_t>(Equalizer::kBandCount) + i] = bassNow[i];
    }
    boostDb_ = HeadroomManager::peakResponseDb(all, sampleRate_);
    const bool autoOn = autoHeadroom_.load(std::memory_order_relaxed);
    const double preamp = autoOn ? HeadroomManager::preampForBoost(boostDb_) : 0.0;
    preamp_.setTargetDb(preamp);
    preampT_.store(preamp, std::memory_order_relaxed);
    totalBoostDbT_.store(boostDb_, std::memory_order_relaxed);
    eqActiveT_.store(!eq_.isFlat(), std::memory_order_relaxed);

    if (detailed) {
        eqBoostDbT_.store(HeadroomManager::peakResponseDb(eqOnly, sampleRate_), std::memory_order_relaxed);
        std::array<BiquadCoeffs, BassProcessor::kStages> bassOnly{};
        std::copy(bassNow.begin(), bassNow.end(), bassOnly.begin());
        bassBoostDbT_.store(HeadroomManager::peakResponseDb(bassOnly, sampleRate_), std::memory_order_relaxed);
    }

    // A/B: while the bass is bypassed, lift/lower the signal by what the bass (with its preamp) would have done to
    // the loudness, so both sides are heard at about the same level.
    double match = 0.0;
    if (compareOff_.load(std::memory_order_relaxed) && bassSettings_.enabled) {
        const std::vector<BiquadCoeffs> bassTarget = bass_.targetCoefficients();
        std::array<BiquadCoeffs, Equalizer::kBandCount + BassProcessor::kStages> withBass{};
        std::copy(eqOnly.begin(), eqOnly.end(), withBass.begin());
        for (std::size_t i = 0; i < bassTarget.size(); ++i) {
            withBass[static_cast<std::size_t>(Equalizer::kBandCount) + i] = bassTarget[i];
        }
        const double boostOn = HeadroomManager::peakResponseDb(withBass, sampleRate_);
        const double boostOff = HeadroomManager::peakResponseDb(eqOnly, sampleRate_);
        const double preOn = autoOn ? HeadroomManager::preampForBoost(boostOn) : 0.0;
        const double preOff = autoOn ? HeadroomManager::preampForBoost(boostOff) : 0.0;
        match = HeadroomManager::loudnessChangeDb(withBass, preOn, sampleRate_) -
                HeadroomManager::loudnessChangeDb(eqOnly, preOff, sampleRate_);
        match = std::clamp(match, -9.0, 9.0);
    }
    match_.setTargetDb(match);
    matchDbT_.store(match, std::memory_order_relaxed);
}

void PlaybackDsp::processTone(float* data, int frames) {
    if (!prepared_ || frames <= 0) {
        return;
    }
    stepEq(frames);
    if (const int request = crossfeedRequest_.exchange(-1, std::memory_order_acquire); request >= 0 && channels_ == 2) {
        bs2b_.prepare(sampleRate_, static_cast<BS2B::Preset>(request));
    }
    if (bass_.takeChanged()) {
        coefficientsChanged_ = true;
    }
    if (coefficientsChanged_ || compareOff_.load(std::memory_order_relaxed) != (match_.targetDb() != 0.0)) {
        refreshHeadroom(!eqMoving_ && !bass_.isActive());
        coefficientsChanged_ = false;
    } else if (autoHeadroom_.load(std::memory_order_relaxed) != (preamp_.targetDb() != 0.0) && boostDb_ > HeadroomManager::kNegligibleDb) {
        refreshHeadroom(false);  // the headroom switch was flipped
    } else if (!autoHeadroom_.load(std::memory_order_relaxed) && preamp_.targetDb() != 0.0) {
        refreshHeadroom(false);
    }

    preamp_.apply(data, frames, channels_, sampleRate_);
    eq_.process(data, frames);
    bass_.process(data, frames);
    if (bass_.takeChanged()) {
        coefficientsChanged_ = true;  // redesigned during the glide: the next block re-measures the headroom
    }
    bassActiveT_.store(bass_.isActive(), std::memory_order_relaxed);
    match_.apply(data, frames, channels_, sampleRate_);
    if (crossfeedOn_.load(std::memory_order_relaxed) && channels_ == 2) {
        bs2b_.process(data, frames);
    }
}

void PlaybackDsp::processSafety(float* data, int frames) {
    if (!prepared_ || frames <= 0) {
        return;
    }
    const std::size_t samples = static_cast<std::size_t>(frames) * static_cast<std::size_t>(channels_);
    if (channels_ >= 2 && mono_.load(std::memory_order_relaxed)) {
        for (int f = 0; f < frames; ++f) {
            float* frame = data + static_cast<std::size_t>(f) * static_cast<std::size_t>(channels_);
            float sum = 0.0f;
            for (int c = 0; c < channels_; ++c) sum += frame[c];
            const float mixed = sum / static_cast<float>(channels_);
            for (int c = 0; c < channels_; ++c) frame[c] = mixed;
        }
    }
    if (const std::uint32_t g = limiterGeneration_.load(std::memory_order_acquire); g != seenLimiterGeneration_) {
        seenLimiterGeneration_ = g;
        limiter_.setCeilingDb(ceiling_.load(std::memory_order_relaxed));
        limiter_.setEnabled(limiterOn_.load(std::memory_order_relaxed));
    }
    limiter_.process(data, static_cast<std::size_t>(frames));

    // Last resort. A finite, in-range signal never trips this; if it does, that is counted as a DSP fault.
    std::uint64_t tripped = 0;
    for (std::size_t i = 0; i < samples; ++i) {
        const float v = data[i];
        if (!(v >= -1.0f && v <= 1.0f)) {
            data[i] = std::isfinite(v) ? (v > 0 ? 1.0f : -1.0f) : 0.0f;
            ++tripped;
        }
    }
    if (tripped != 0) {
        guard_.fetch_add(tripped, std::memory_order_relaxed);
    }
}

DspTelemetry PlaybackDsp::sample() {
    DspTelemetry t;
    t.limiterReductionDb = limiter_.gainReductionDb();
    t.maxLimiterReductionDb = limiter_.takeMaxGainReductionDb();
    const double peak = limiter_.takeOutputPeak();
    t.outputPeakDbfs = peak > 0.0 ? 20.0 * std::log10(peak) : -120.0;
    t.limiterCeilingDb = ceiling_.load(std::memory_order_relaxed);
    t.limiterEnabled = limiterOn_.load(std::memory_order_relaxed);
    t.limitedFrames = limiter_.limitedFrames();
    t.guardActivations = guard_.load(std::memory_order_relaxed);
    t.preampDb = preampT_.load(std::memory_order_relaxed);
    t.eqBoostDb = eqBoostDbT_.load(std::memory_order_relaxed);
    t.bassBoostDb = bassBoostDbT_.load(std::memory_order_relaxed);
    t.totalBoostDb = totalBoostDbT_.load(std::memory_order_relaxed);
    t.abMatchGainDb = matchDbT_.load(std::memory_order_relaxed);
    t.eqActive = eqActiveT_.load(std::memory_order_relaxed);
    t.bassActive = bassActiveT_.load(std::memory_order_relaxed);
    t.crossfeedActive = crossfeedOn_.load(std::memory_order_relaxed) && channels_ == 2;
    t.latencyFrames = limiter_.latencyFrames();
    return t;
}

}  // namespace lyric::core
