#pragma once

// Test helpers: tiny synthesisers for rhythm and harmony, so analysis code
// (tempo, key, transitions) can be tested on audio whose true answer is
// known exactly - no audio files needed.

#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace lyric::testing {

/// Kick-drum track: a decaying 90 Hz thump on every beat starting at
/// `firstBeatSeconds`, and (optionally) a quiet noisy hi-hat halfway
/// between beats. Mono, amplitude <= ~0.9.
inline std::vector<float> makeDrumTrack(double bpm, double firstBeatSeconds, double seconds,
                                        double sampleRate, bool offbeatHats = false) {
    const auto total = static_cast<std::size_t>(seconds * sampleRate);
    std::vector<float> out(total, 0.0f);
    const double period = 60.0 / bpm;
    std::uint32_t noise = 12345;

    for (double t = firstBeatSeconds; t < seconds; t += period) {
        const auto start = static_cast<std::size_t>(t * sampleRate);
        const auto length = static_cast<std::size_t>(0.12 * sampleRate);
        for (std::size_t i = 0; i < length && start + i < total; ++i) {
            const double age = static_cast<double>(i) / sampleRate;
            out[start + i] += static_cast<float>(0.8 * std::sin(2.0 * std::numbers::pi * 90.0 * age) *
                                                 std::exp(-age / 0.03));
        }
        if (offbeatHats) {
            const auto hatStart = static_cast<std::size_t>((t + period / 2.0) * sampleRate);
            const auto hatLength = static_cast<std::size_t>(0.03 * sampleRate);
            for (std::size_t i = 0; i < hatLength && hatStart + i < total; ++i) {
                noise = noise * 1664525u + 1013904223u;
                const double n = static_cast<double>((noise >> 16) & 0xFFFF) / 32768.0 - 1.0;
                const double age = static_cast<double>(i) / sampleRate;
                out[hatStart + i] += static_cast<float>(0.15 * n * std::exp(-age / 0.01));
            }
        }
    }
    return out;
}

/// A chord is a list of MIDI note numbers (60 = middle C).
using Chord = std::vector<int>;

/// Sustained chords, `secondsPerChord` each, every note with a few
/// harmonics like a real instrument. Mono.
inline std::vector<float> makeChordProgression(const std::vector<Chord>& chords,
                                               double secondsPerChord, double sampleRate) {
    const auto perChord = static_cast<std::size_t>(secondsPerChord * sampleRate);
    std::vector<float> out(perChord * chords.size(), 0.0f);

    for (std::size_t c = 0; c < chords.size(); ++c) {
        for (int midi : chords[c]) {
            const double frequency = 440.0 * std::pow(2.0, (midi - 69) / 12.0);
            for (std::size_t i = 0; i < perChord; ++i) {
                const double t = static_cast<double>(i) / sampleRate;
                double sample = 0.0;
                for (int harmonic = 1; harmonic <= 4; ++harmonic) {
                    sample += std::sin(2.0 * std::numbers::pi * frequency * harmonic * t) / harmonic;
                }
                out[c * perChord + i] += static_cast<float>(0.12 * sample);
            }
        }
    }
    return out;
}

/// Shifts every note of every chord by `semitones`.
inline std::vector<Chord> transpose(std::vector<Chord> chords, int semitones) {
    for (Chord& chord : chords) {
        for (int& note : chord) {
            note += semitones;
        }
    }
    return chords;
}

/// Repeats a progression until it lasts at least `seconds`.
inline std::vector<float> makeLoopedProgression(const std::vector<Chord>& chords,
                                                double secondsPerChord, double seconds,
                                                double sampleRate) {
    const std::vector<float> once = makeChordProgression(chords, secondsPerChord, sampleRate);
    const auto wanted = static_cast<std::size_t>(seconds * sampleRate);
    std::vector<float> out;
    while (out.size() < wanted) {
        out.insert(out.end(), once.begin(), once.end());
    }
    out.resize(wanted);
    return out;
}

// Common progressions (I - IV - V - I), as MIDI chords in the octave around middle C.
inline std::vector<Chord> cMajorProgression() {
    return {{60, 64, 67}, {65, 69, 72}, {67, 71, 74}, {60, 64, 67}};
}
inline std::vector<Chord> aMinorProgression() {
    return {{57, 60, 64}, {62, 65, 69}, {64, 67, 71}, {57, 60, 64}};  // Am, Dm, Em, Am
}

} // namespace lyric::testing
