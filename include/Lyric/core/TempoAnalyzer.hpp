#pragma once

#include <optional>
#include <vector>

namespace lyric::core {

struct TempoEstimate {
    double bpm = 0.0;                ///< Beats per minute (fractional, e.g. 127.4).
    double confidence = 0.0;         ///< 0..1 - how strongly the audio repeats at this tempo.
    double beatPeriodSeconds = 0.0;  ///< 60 / bpm.

    /// Time (seconds from the start of the analysed buffer) of ONE beat,
    /// in the range [0, beatPeriodSeconds). Every other beat is this plus a
    /// whole number of periods.
    double beatPhaseSeconds = 0.0;
};

/// Estimates the tempo of a mono audio buffer (Module 1: "analyse track
/// BPM"). Works best on 20+ seconds of music; accepts anything from about
/// 5 seconds up.
///
/// Method: spectral flux (how fast the spectrum changes - drum hits make
/// it spike) gives an "onset strength" curve; autocorrelation of that
/// curve shows how far apart the repeats are; the strongest repeat
/// spacing inside 60-200 BPM (with a mild preference for ~120 BPM, to
/// avoid reporting half or double tempo) is the beat period. A comb
/// search then finds where the beats sit in time.
///
/// `sampleRate` is that of `mono`. Around 11 kHz is plenty and fastest.
/// Returns std::nullopt if the buffer is too short or has no rhythm.
std::optional<TempoEstimate> estimateTempo(const std::vector<float>& mono, double sampleRate);

/// How busy the audio is, as the average onset strength (spectral flux) over
/// the buffer: near 0 for sustained tones and pads, larger the more often and
/// the harder the spectrum is hit (drums, plucked or percussive material).
/// Feeds the "Energy" score. Returns 0 if the buffer is too short.
double meanOnsetStrength(const std::vector<float>& mono, double sampleRate);

/// Like estimateTempo(), but the beat period is already known (from an
/// earlier analysis of another part of the track), so only the beat
/// PHASE is searched. Used to locate beats near the END of a track, where
/// a global tempo estimate would have drifted. Returns the time in
/// [0, beatPeriodSeconds) of one beat within `mono`.
std::optional<double> estimateBeatPhase(const std::vector<float>& mono, double sampleRate,
                                        double beatPeriodSeconds);

} // namespace lyric::core
