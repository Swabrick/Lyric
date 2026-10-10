#include "Lyric/core/TempoAnalyzer.hpp"

#include "Fft.hpp"

#include <algorithm>
#include <cmath>
#include <complex>

namespace lyric::core {

namespace {

constexpr std::size_t kFrameSize = 512;
constexpr std::size_t kHop = 64;
constexpr double kMinBpm = 60.0;
constexpr double kMaxBpm = 200.0;

// A drum hit shows up in the flux curve slightly BEFORE the hit's loudest
// moment: the analysis window starts catching it as soon as it slides over
// the hit's first samples. The reported frame time is the window's START, so
// this measured offset (about one third of the window, found by testing
// against synthetic drum tracks) is added to line beat times up with the
// audio.
constexpr double kOnsetLatencySeconds = 0.033;

// Bins 1..kLowBins cover roughly 20-260 Hz at the ~11 kHz analysis rate:
// kick drum and bass. Kicks usually land ON the beat while hi-hats and
// snares often sit off it, so the beat PHASE is judged mostly from this
// band.
constexpr std::size_t kLowBins = 12;

// Below this peak onset strength the audio has no real drum hits - e.g. a
// steady tone, whose tiny residual flux ripples with perfect (and
// meaningless) regularity. Measured: a sustained tone peaks near 0.002,
// drums 40 dB quieter than full scale still reach 0.3.
constexpr double kMinOnsetStrength = 0.02;

struct Envelope {
    std::vector<double> values;      // onset strength per analysis frame (all frequencies)
    std::vector<double> lowValues;   // same, bass band only
    double frameRate = 0.0;          // frames per second
};

// Onset-strength curve: positive change of log-compressed magnitude
// spectrum between consecutive frames, minus a slow moving average so only
// the "spikes" remain.
Envelope computeOnsetEnvelope(const std::vector<float>& mono, double sampleRate) {
    Envelope env;
    env.frameRate = sampleRate / static_cast<double>(kHop);
    if (mono.size() < kFrameSize + kHop * 8) {
        return env;
    }

    static const detail::Fft fft(kFrameSize);
    static const std::vector<double> window = detail::makeHannWindow(kFrameSize);

    const std::size_t frameCount = (mono.size() - kFrameSize) / kHop + 1;
    const std::size_t bins = kFrameSize / 2;

    std::vector<std::complex<double>> buffer(kFrameSize);
    std::vector<double> previous(bins, 0.0);
    std::vector<double> flux(frameCount, 0.0);
    std::vector<double> lowFlux(frameCount, 0.0);

    for (std::size_t frame = 0; frame < frameCount; ++frame) {
        const float* samples = mono.data() + frame * kHop;
        for (std::size_t i = 0; i < kFrameSize; ++i) {
            buffer[i] = {static_cast<double>(samples[i]) * window[i], 0.0};
        }
        fft.forward(buffer.data());

        double total = 0.0;
        double low = 0.0;
        for (std::size_t k = 1; k < bins; ++k) {
            const double magnitude = std::abs(buffer[k]) / static_cast<double>(kFrameSize / 2);
            const double compressed = std::log1p(100.0 * magnitude);
            const double rise = std::max(0.0, compressed - previous[k]);
            total += rise;
            if (k <= kLowBins) {
                low += rise;
            }
            previous[k] = compressed;
        }
        flux[frame] = (frame == 0) ? 0.0 : total;  // frame 0 has no predecessor
        lowFlux[frame] = (frame == 0) ? 0.0 : low;
    }

    // Subtract a centred moving average (~0.5 s), keep only the positive part.
    const auto halfWindow = static_cast<std::size_t>(std::max(1.0, 0.25 * env.frameRate));
    std::vector<double> prefix(frameCount + 1, 0.0);
    for (std::size_t i = 0; i < frameCount; ++i) {
        prefix[i + 1] = prefix[i] + flux[i];
    }
    std::vector<double> lowPrefix(frameCount + 1, 0.0);
    for (std::size_t i = 0; i < frameCount; ++i) {
        lowPrefix[i + 1] = lowPrefix[i] + lowFlux[i];
    }
    env.values.resize(frameCount);
    env.lowValues.resize(frameCount);
    for (std::size_t i = 0; i < frameCount; ++i) {
        const std::size_t lo = i > halfWindow ? i - halfWindow : 0;
        const std::size_t hi = std::min(frameCount, i + halfWindow + 1);
        const double count = static_cast<double>(hi - lo);
        env.values[i] = std::max(0.0, flux[i] - (prefix[hi] - prefix[lo]) / count);
        env.lowValues[i] = std::max(0.0, lowFlux[i] - (lowPrefix[hi] - lowPrefix[lo]) / count);
    }
    return env;
}

// Time in seconds of analysis frame `index`'s onset (see kOnsetLatencySeconds).
double frameTime(std::size_t index, double sampleRate) {
    return static_cast<double>(index * kHop) / sampleRate + kOnsetLatencySeconds;
}

// Finds the beat phase for a known period by testing every possible offset
// within one period and picking the one whose comb of beats collects the
// most onset energy.
std::optional<double> findPhase(const Envelope& env, double sampleRate, double periodSeconds) {
    const double periodFrames = periodSeconds * env.frameRate;
    if (periodFrames < 2.0 || env.values.size() < static_cast<std::size_t>(periodFrames * 3)) {
        return std::nullopt;
    }

    // Judge beat placement mostly by the bass band (kicks), with a smaller
    // contribution from all frequencies in case the track has little bass.
    // Each curve is scaled by its own peak so neither dominates by volume.
    const double maxAll = *std::max_element(env.values.begin(), env.values.end());
    const double maxLow = *std::max_element(env.lowValues.begin(), env.lowValues.end());
    std::vector<double> combined(env.values.size(), 0.0);
    for (std::size_t i = 0; i < combined.size(); ++i) {
        combined[i] = (maxLow > 0.0 ? env.lowValues[i] / maxLow : 0.0) +
                      0.3 * (maxAll > 0.0 ? env.values[i] / maxAll : 0.0);
    }

    double bestScore = -1.0;
    double bestOffsetFrames = 0.0;
    const auto steps = static_cast<std::size_t>(periodFrames);
    for (std::size_t s = 0; s < steps; ++s) {
        double score = 0.0;
        for (double position = static_cast<double>(s); position < static_cast<double>(env.values.size());
             position += periodFrames) {
            // Each beat gathers the strongest onset within +-1 frame, so a
            // slightly off-grid hit still counts.
            const auto centre = static_cast<std::size_t>(position);
            const std::size_t lo = centre > 0 ? centre - 1 : 0;
            const std::size_t hi = std::min(combined.size() - 1, centre + 1);
            double local = 0.0;
            for (std::size_t i = lo; i <= hi; ++i) {
                local = std::max(local, combined[i]);
            }
            score += local;
        }
        if (score > bestScore) {
            bestScore = score;
            bestOffsetFrames = static_cast<double>(s);
        }
    }

    double phase = frameTime(0, sampleRate) + bestOffsetFrames / env.frameRate;
    phase = std::fmod(phase, periodSeconds);
    if (phase < 0.0) {
        phase += periodSeconds;
    }
    return phase;
}

} // namespace

std::optional<TempoEstimate> estimateTempo(const std::vector<float>& mono, double sampleRate) {
    const Envelope env = computeOnsetEnvelope(mono, sampleRate);
    const std::size_t n = env.values.size();
    if (n == 0 || *std::max_element(env.values.begin(), env.values.end()) < kMinOnsetStrength) {
        return std::nullopt;
    }

    const double minLagD = 60.0 * env.frameRate / kMaxBpm;
    const double maxLagD = 60.0 * env.frameRate / kMinBpm;
    const auto minLag = static_cast<std::size_t>(std::floor(minLagD));
    const auto maxLag = static_cast<std::size_t>(std::ceil(maxLagD)) + 1;
    if (n < maxLag * 3) {
        return std::nullopt;  // need at least ~3 beats at the slowest tempo
    }

    // Unbiased autocorrelation: r[lag] = mean of e[t] * e[t + lag].
    double energy = 0.0;
    for (double v : env.values) {
        energy += v * v;
    }
    if (energy <= 1e-12) {
        return std::nullopt;  // silence / no onsets
    }
    const double r0 = energy / static_cast<double>(n);

    const std::size_t lagLimit = std::min(n - 1, maxLag * 2 + 2);
    std::vector<double> r(lagLimit + 1, 0.0);
    for (std::size_t lag = 1; lag <= lagLimit; ++lag) {
        double sum = 0.0;
        for (std::size_t t = 0; t + lag < n; ++t) {
            sum += env.values[t] * env.values[t + lag];
        }
        r[lag] = sum / static_cast<double>(n - lag);
    }

    // Score each candidate lag. Repeats at 2x the lag (every other beat)
    // add evidence; a mild preference for ~120 BPM (log-normal, about 1.4
    // octaves wide) breaks ties between half and double tempo.
    auto scoreAt = [&](std::size_t lag) {
        double score = r[lag];
        if (lag * 2 <= lagLimit) {
            score += 0.5 * r[lag * 2];
        }
        const double bpm = 60.0 * env.frameRate / static_cast<double>(lag);
        const double octaves = std::log2(bpm / 120.0);
        return score * std::exp(-0.5 * (octaves / 1.4) * (octaves / 1.4));
    };

    std::size_t bestLag = minLag;
    double bestScore = -1.0;
    for (std::size_t lag = std::max<std::size_t>(minLag, 2); lag <= maxLag && lag < lagLimit; ++lag) {
        const double score = scoreAt(lag);
        // Only accept local peaks so a slope next to a big peak doesn't win.
        if (score >= scoreAt(lag - 1) && score >= scoreAt(lag + 1) && score > bestScore) {
            bestScore = score;
            bestLag = lag;
        }
    }
    if (bestScore <= 0.0) {
        return std::nullopt;
    }

    // Parabolic interpolation through the three points around the peak gives
    // a fractional lag, far finer than the one-frame resolution.
    const double a = r[bestLag - 1];
    const double b = r[bestLag];
    const double c = r[bestLag + 1];
    const double denominator = a - 2.0 * b + c;
    double fractionalLag = static_cast<double>(bestLag);
    if (std::abs(denominator) > 1e-12) {
        fractionalLag += std::clamp(0.5 * (a - c) / denominator, -0.5, 0.5);
    }

    // Confidence = how far the winning repeat stands above the AVERAGE
    // autocorrelation level (what pure noise or a flat tone produces), as a
    // fraction of the most it could stand above it (the curve's own energy r0).
    // Steady rhythm -> close to 1; noise or drone -> close to 0.
    double baseline = 0.0;
    std::size_t counted = 0;
    for (std::size_t lag = std::max<std::size_t>(minLag, 1); lag <= maxLag && lag <= lagLimit; ++lag) {
        baseline += r[lag];
        ++counted;
    }
    baseline /= static_cast<double>(std::max<std::size_t>(counted, 1));

    TempoEstimate estimate;
    estimate.beatPeriodSeconds = fractionalLag / env.frameRate;
    estimate.bpm = 60.0 / estimate.beatPeriodSeconds;
    estimate.confidence =
        r0 - baseline > 1e-12 ? std::clamp((r[bestLag] - baseline) / (r0 - baseline), 0.0, 1.0) : 0.0;

    const auto phase = findPhase(env, sampleRate, estimate.beatPeriodSeconds);
    estimate.beatPhaseSeconds = phase.value_or(0.0);
    return estimate;
}

double meanOnsetStrength(const std::vector<float>& mono, double sampleRate) {
    const Envelope env = computeOnsetEnvelope(mono, sampleRate);
    if (env.values.empty()) {
        return 0.0;
    }
    double sum = 0.0;
    for (double v : env.values) {
        sum += v;
    }
    return sum / static_cast<double>(env.values.size());
}

std::optional<double> estimateBeatPhase(const std::vector<float>& mono, double sampleRate,
                                        double beatPeriodSeconds) {
    if (beatPeriodSeconds <= 0.0) {
        return std::nullopt;
    }
    const Envelope env = computeOnsetEnvelope(mono, sampleRate);
    if (env.values.empty() || *std::max_element(env.values.begin(), env.values.end()) < kMinOnsetStrength) {
        return std::nullopt;
    }
    return findPhase(env, sampleRate, beatPeriodSeconds);
}

} // namespace lyric::core
