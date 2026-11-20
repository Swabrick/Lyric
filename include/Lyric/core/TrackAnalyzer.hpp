#pragma once

#include "Lyric/core/ActivityAnalysis.hpp"
#include "Lyric/core/KeyAnalyzer.hpp"
#include "Lyric/core/PhraseAnalysis.hpp"
#include "Lyric/core/LoudnessMeter.hpp"

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace lyric::core {

/// Everything the transition planner needs to know about one track.
/// Produced once per track (in the background) and cacheable.
struct TrackAnalysis {
    double durationSeconds = 0.0;

    /// Integrated loudness (EBU R128); nullopt for silent tracks.
    std::optional<double> loudnessLufs;

    /// Highest absolute sample value seen (1.0 = full scale).
    double peak = 0.0;

    /// Highest inter-sample ("true") peak, linear (1.0 = full scale). Always >= peak.
    double truePeak = 0.0;

    /// Loudness range in LU; empty for audio shorter than a few seconds.
    std::optional<double> loudnessRangeLu;

    /// Tempo of the track; 0 if no steady beat was found.
    double bpm = 0.0;
    double bpmConfidence = 0.0;
    double beatPeriodSeconds = 0.0;

    /// Time (seconds from the start of the track) of a beat near the
    /// START: the first beat grid line. Only set when bpm > 0.
    std::optional<double> openingBeatSeconds;

    /// Time of the last beat before the END of the track. Measured
    /// separately from the opening beat because a tempo estimate that is
    /// 0.1% off would put the beat grid half a beat out by the end of a
    /// 4-minute song. Only set when bpm > 0.
    std::optional<double> closingBeatSeconds;

    /// Key of the first ~60 s and the last ~30 s: a transition cares how
    /// the outgoing track ENDS and the incoming one BEGINS.
    std::optional<KeyEstimate> openingKey;
    std::optional<KeyEstimate> closingKey;

    /// Mean onset strength of the opening ~60 s (see meanOnsetStrength()):
    /// roughly 0.1 for a pad, 0.3 for a plain kick pattern, 0.9 for busy drums.
    double activity = 0.0;

    /// Lead-vocal and percussion timelines (null for streams, for older stored analyses, or when the analysis
    /// could not run). Shared, immutable: copying a TrackAnalysis does not copy the timelines.
    std::shared_ptr<const ActivityProfile> musical;

    /// Bar and phrase structure on the beat grid (empty unless the tempo was reliable and the song long enough):
    /// the first beat of the bar (0..3 beats after the opening beat) and where each 4 or 8 bar phrase starts.
    int downbeatPhase = -1;
    double downbeatConfidence = 0.0;
    int barsPerPhrase = 0;
    double phraseConfidence = 0.0;
    std::vector<double> phraseStarts;
    /// 0-10 "energy" for display, derived from loudness, tempo and activity
    /// (see computeEnergy()). 0 for silent tracks.
    double energy = 0.0;
};

/// Feeds a track through loudness, tempo and key analysis in a single
/// pass over its audio. Call process() with consecutive chunks of
/// interleaved float samples, then finish() once.
///
/// Memory stays small regardless of track length: only the first 60 s and
/// last 30 s (downsampled to ~11 kHz mono) are kept for tempo and key.
class TrackAnalyzer {
public:
    TrackAnalyzer(int sampleRate, int channelCount);
    ~TrackAnalyzer();

    TrackAnalyzer(const TrackAnalyzer&) = delete;
    TrackAnalyzer& operator=(const TrackAnalyzer&) = delete;

    void process(const float* interleaved, std::size_t frameCount);

    /// Runs the tempo/key analysis on what was collected and returns the
    /// result. Call once, after the last process().
    TrackAnalysis finish();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/// Decodes the file at `path` and analyses it. Blocking and CPU-heavy: run
/// on a worker thread. Returns std::nullopt if it can't be decoded, or if
/// `shouldContinue` returned false part-way (a cancelled, half-finished
/// analysis is never returned).
std::optional<TrackAnalysis> analyzeFile(const std::string& path,
                                         const std::function<bool()>& shouldContinue = [] { return true; });

} // namespace lyric::core
