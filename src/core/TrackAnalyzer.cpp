#include "Lyric/core/TrackAnalyzer.hpp"

#include "Lyric/core/ActivityAnalysis.hpp"
#include "Lyric/core/AudioDecoder.hpp"
#include "Lyric/core/Energy.hpp"
#include "Lyric/core/TempoAnalyzer.hpp"
#include "Lyric/core/TruePeak.hpp"

#include <algorithm>
#include <cmath>

namespace lyric::core {

namespace {

constexpr double kTargetRate = 11025.0;  // analysis sample rate (Hz), approximately
constexpr double kHeadSeconds = 60.0;
constexpr double kTailSeconds = 30.0;

} // namespace

struct TrackAnalyzer::Impl {
    int sampleRate;
    int channelCount;
    LoudnessMeter loudness;
    TruePeakMeter truePeak;
    ActivityExtractor activity;

    // Downsampling: average every `factor` mono frames into one sample.
    int factor;
    double analysisRate;
    double accumulator = 0.0;
    int accumulated = 0;

    std::size_t totalFrames = 0;
    std::size_t decimatedCount = 0;
    double peak = 0.0;

    std::vector<float> head;        // first kHeadSeconds, downsampled
    std::size_t headCapacity;
    std::vector<float> tailRing;    // last kTailSeconds, downsampled (circular)
    std::size_t tailCapacity;
    std::size_t tailWrite = 0;

    Impl(int rate, int channels)
        : sampleRate(rate),
          channelCount(channels),
          loudness(rate, channels),
          truePeak(channels),
          activity(rate, channels),
          factor(std::max(1, static_cast<int>(std::lround(rate / kTargetRate)))),
          analysisRate(static_cast<double>(rate) / factor),
          headCapacity(static_cast<std::size_t>(kHeadSeconds * analysisRate)),
          tailCapacity(static_cast<std::size_t>(kTailSeconds * analysisRate)) {
        tailRing.assign(tailCapacity, 0.0f);
    }

    void pushDecimated(float value) {
        ++decimatedCount;
        if (head.size() < headCapacity) {
            head.push_back(value);
        }
        tailRing[tailWrite] = value;
        tailWrite = (tailWrite + 1) % tailCapacity;
    }

    // The tail ring in chronological order (only what has actually been written).
    std::vector<float> linearTail() const {
        const std::size_t filled = std::min(decimatedCount, tailCapacity);
        std::vector<float> out(filled);
        const std::size_t start = decimatedCount >= tailCapacity ? tailWrite : 0;
        for (std::size_t i = 0; i < filled; ++i) {
            out[i] = tailRing[(start + i) % tailCapacity];
        }
        return out;
    }
};

TrackAnalyzer::TrackAnalyzer(int sampleRate, int channelCount)
    : impl_(std::make_unique<Impl>(sampleRate, channelCount)) {}

TrackAnalyzer::~TrackAnalyzer() = default;

void TrackAnalyzer::process(const float* interleaved, std::size_t frameCount) {
    Impl& s = *impl_;
    const auto channels = static_cast<std::size_t>(s.channelCount);

    s.loudness.process(interleaved, frameCount);
    s.truePeak.process(interleaved, frameCount);
    s.activity.process(interleaved, frameCount);
    s.totalFrames += frameCount;

    for (std::size_t frame = 0; frame < frameCount; ++frame) {
        double mono = 0.0;
        for (std::size_t ch = 0; ch < channels; ++ch) {
            const double sample = interleaved[frame * channels + ch];
            s.peak = std::max(s.peak, std::abs(sample));
            mono += sample;
        }
        s.accumulator += mono / static_cast<double>(channels);

        if (++s.accumulated == s.factor) {
            s.pushDecimated(static_cast<float>(s.accumulator / s.factor));
            s.accumulator = 0.0;
            s.accumulated = 0;
        }
    }
}

TrackAnalysis TrackAnalyzer::finish() {
    Impl& s = *impl_;

    TrackAnalysis result;
    result.durationSeconds = static_cast<double>(s.totalFrames) / s.sampleRate;
    result.loudnessLufs = s.loudness.integratedLoudness();
    result.peak = s.peak;
    s.truePeak.finish();
    result.truePeak = std::max(s.peak, s.truePeak.truePeak());
    result.loudnessRangeLu = s.loudness.loudnessRange();
    result.musical = std::make_shared<const ActivityProfile>(s.activity.finish());

    const std::vector<float> tail = s.linearTail();

    // --- Tempo: from the opening, then beat phase again near the end ---
    if (const auto tempo = estimateTempo(s.head, s.analysisRate)) {
        result.bpm = tempo->bpm;
        result.bpmConfidence = tempo->confidence;
        result.beatPeriodSeconds = tempo->beatPeriodSeconds;
        result.openingBeatSeconds = tempo->beatPhaseSeconds;

        if (const auto tailPhase = estimateBeatPhase(tail, s.analysisRate, tempo->beatPeriodSeconds)) {
            const double tailStart =
                static_cast<double>(s.decimatedCount - tail.size()) / s.analysisRate;
            const double period = tempo->beatPeriodSeconds;
            // Last grid line at or before the end of the track.
            const double beatsAfter = std::floor((result.durationSeconds - tailStart - *tailPhase) / period);
            result.closingBeatSeconds = tailStart + *tailPhase + beatsAfter * period;
        }
    }

    // --- Key: how the track starts and how it ends ---
    result.openingKey = estimateKey(s.head, s.analysisRate);
    result.closingKey = estimateKey(tail, s.analysisRate);

    // --- Energy: loudness + tempo + how busy the opening is ---
    result.activity = meanOnsetStrength(s.head, s.analysisRate);
    result.energy = computeEnergy(result.loudnessLufs, result.bpm, result.bpmConfidence, result.activity);

    // Bars and phrases, when there is a steady beat to hang them on.
    if (result.bpm > 0.0 && result.bpmConfidence >= 0.3 && result.beatPeriodSeconds > 0.0 && result.openingBeatSeconds) {
        const PhraseStructure ps = analyzePhrases(s.activity.hopFeatures(), result.musical.get(), *result.openingBeatSeconds,
                                                  result.beatPeriodSeconds, result.durationSeconds);
        result.downbeatPhase = ps.downbeatPhase;
        result.downbeatConfidence = ps.downbeatConfidence;
        result.barsPerPhrase = ps.barsPerPhrase;
        result.phraseConfidence = ps.phraseConfidence;
        result.phraseStarts = ps.phraseStarts;
    }
    return result;
}

std::optional<TrackAnalysis> analyzeFile(const std::string& path,
                                         const std::function<bool()>& shouldContinue) {
    if (AudioDecoder::isRemote(path)) {
        return std::nullopt;  // a streamed song is not fetched a second time just to measure it
    }
    AudioDecoder decoder;
    AudioDecoder::StreamInfo info;
    std::unique_ptr<TrackAnalyzer> analyzer;
    bool cancelled = false;

    // Same trick as measureFileLoudness(): the decoder fills `info` before
    // the first callback, so the analyser can be built on the first block.
    const bool ok = decoder.decode(
        path, info,
        [&](const float* samples, int frames) {
            if (!analyzer) {
                analyzer = std::make_unique<TrackAnalyzer>(info.sampleRate, info.channelCount);
            }
            analyzer->process(samples, static_cast<std::size_t>(frames));
        },
        [&]() {
            if (!shouldContinue()) {
                cancelled = true;
                return false;
            }
            return true;
        });

    if (cancelled || !ok || !analyzer) {
        return std::nullopt;
    }
    return analyzer->finish();
}

} // namespace lyric::core
