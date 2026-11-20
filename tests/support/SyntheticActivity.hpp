#pragma once

// Synthetic stand-ins for musical material, for testing the vocal / percussion detectors and the transition
// planner. They are caricatures on purpose: a "voice" is a harmonic stack under moving formants with vibrato, a
// "pad" is a wide-stereo chord, "drums" are a kick / snare / hat pattern.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <random>
#include <vector>

namespace lyric::testing {

/// Interleaved stereo.
using Stereo = std::vector<float>;

inline Stereo makeSilence(int rate, double seconds) {
    return Stereo(static_cast<std::size_t>(rate * seconds) * 2, 0.0f);
}

/// A sung line: centred, harmonic, formant-shaped, with vibrato, syllable movement and a new note every ~0.55 s.
inline Stereo makeVoice(int rate, double seconds, double amplitude = 0.25, unsigned seed = 1) {
    const std::size_t frames = static_cast<std::size_t>(rate * seconds);
    Stereo out(frames * 2, 0.0f);
    std::mt19937 rng(seed);
    const double notes[] = {196.0, 220.0, 247.0, 261.6, 293.7, 262.0, 220.0, 247.0};
    double phase = 0.0;
    for (std::size_t i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / rate;
        const int noteIndex = static_cast<int>(t / 0.55) % 8;
        const double vibrato = 1.0 + 0.012 * std::sin(2.0 * std::numbers::pi * 5.6 * t);
        const double f0 = notes[noteIndex] * vibrato;
        phase += 2.0 * std::numbers::pi * f0 / rate;
        // Vowel formants drift slowly (an "ah" sliding toward "ee").
        const double drift = 0.5 + 0.5 * std::sin(2.0 * std::numbers::pi * 0.7 * t);
        const double f1 = 650.0 - 300.0 * drift, f2 = 1200.0 + 1100.0 * drift, f3 = 2700.0;
        double v = 0.0;
        for (int h = 1; h <= 24; ++h) {
            const double f = f0 * h;
            if (f > 0.45 * rate) break;
            const auto g = [&](double c, double w) { return std::exp(-0.5 * std::pow((f - c) / w, 2.0)); };
            const double env = 1.0 * g(f1, 120.0) + 0.6 * g(f2, 220.0) + 0.3 * g(f3, 300.0) + 0.08 / h;
            v += env / h * std::sin(static_cast<double>(h) * phase);
        }
        const double syllable = 0.75 + 0.25 * std::sin(2.0 * std::numbers::pi * 3.8 * t);
        const float s = static_cast<float>(amplitude * 1.6 * v * syllable);
        out[i * 2] = s;
        out[i * 2 + 1] = s;
    }
    return out;
}

/// A held, wide-stereo chord: different (detuned, differently phased) content in each ear, no centre.
inline Stereo makeWidePad(int rate, double seconds, double amplitude = 0.2, unsigned seed = 2) {
    const std::size_t frames = static_cast<std::size_t>(rate * seconds);
    Stereo out(frames * 2, 0.0f);
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> ph(0.0, 6.28);
    const double chord[] = {130.8, 164.8, 196.0, 261.6, 329.6};
    double pl[5], pr[5];
    for (int k = 0; k < 5; ++k) { pl[k] = ph(rng); pr[k] = ph(rng); }
    for (std::size_t i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / rate;
        double l = 0.0, r = 0.0;
        for (int k = 0; k < 5; ++k) {
            for (int h = 1; h <= 4; ++h) {
                l += std::sin(2.0 * std::numbers::pi * chord[k] * 1.003 * h * t + pl[k] * h) / (h * 1.5);
                r += std::sin(2.0 * std::numbers::pi * chord[k] * 0.997 * h * t + pr[k] * h + 1.3) / (h * 1.5);
            }
        }
        out[i * 2] = static_cast<float>(amplitude * 0.35 * l);
        out[i * 2 + 1] = static_cast<float>(amplitude * 0.35 * r);
    }
    return out;
}

/// Kick on every beat, snare on 2 and 4, hats on eighths: centred and percussive.
inline Stereo makeDrums(int rate, double seconds, double bpm = 120.0, double amplitude = 0.6, unsigned seed = 3) {
    const std::size_t frames = static_cast<std::size_t>(rate * seconds);
    Stereo out(frames * 2, 0.0f);
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    const double beat = 60.0 / bpm;
    for (std::size_t i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / rate;
        const double inBeat = std::fmod(t, beat);
        const int beatIndex = static_cast<int>(t / beat);
        double v = 0.0;
        // kick
        v += 0.9 * std::sin(2.0 * std::numbers::pi * (45.0 * inBeat + 80.0 * (1.0 - std::exp(-inBeat * 30.0)) / 30.0)) * std::exp(-inBeat * 18.0);
        // snare on beats 2 and 4
        if (beatIndex % 2 == 1) v += 0.5 * noise(rng) * std::exp(-inBeat * 22.0);
        // hat on the off-beat
        const double inHalf = std::fmod(t, beat / 2.0);
        v += 0.18 * noise(rng) * std::exp(-inHalf * 90.0);
        const float s = static_cast<float>(amplitude * v);
        out[i * 2] = s;
        out[i * 2 + 1] = s;
    }
    return out;
}

/// Drums in 4/4 whose first beat of every bar hits harder (a bigger kick), starting `offsetSeconds` into the beat grid
/// (the first bar starts at t = 0 when offsetSeconds is 0). Centred and percussive.
inline Stereo makeBarDrums(int rate, double seconds, double bpm = 120.0, double amplitude = 0.6, double accent = 1.9) {
    const std::size_t frames = static_cast<std::size_t>(rate * seconds);
    Stereo out(frames * 2, 0.0f);
    std::mt19937 rng(5);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    const double beat = 60.0 / bpm;
    for (std::size_t i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / rate;
        const double inBeat = std::fmod(t, beat);
        const int beatIndex = static_cast<int>(t / beat);
        const double kickGain = beatIndex % 4 == 0 ? accent : 1.0;
        double v = 0.45 * kickGain * std::sin(2.0 * std::numbers::pi * (45.0 * inBeat + 80.0 * (1.0 - std::exp(-inBeat * 30.0)) / 30.0)) * std::exp(-inBeat * 18.0);
        if (beatIndex % 2 == 1) v += 0.3 * noise(rng) * std::exp(-inBeat * 22.0);
        const double inHalf = std::fmod(t, beat / 2.0);
        v += 0.1 * noise(rng) * std::exp(-inHalf * 90.0);
        const float s = static_cast<float>(amplitude * v);
        out[i * 2] = s;
        out[i * 2 + 1] = s;
    }
    return out;
}

/// A 64 s song in 8-bar sections at 120 BPM: drums; drums and voice; drums and a pad; drums and voice. The bar
/// grid starts at 0 and every section change falls on a phrase boundary (16 s, 32 s, 48 s).
inline Stereo makePhrasedSong(int rate) {
    Stereo song = makeBarDrums(rate, 64.0);
    const std::size_t sec = static_cast<std::size_t>(16.0 * rate) * 2;
    Stereo voice = makeVoice(rate, 16.0);
    Stereo pad = makeWidePad(rate, 16.0, 0.3);
    for (std::size_t i = 0; i < voice.size() && sec + i < song.size(); ++i) song[sec + i] += voice[i];
    for (std::size_t i = 0; i < pad.size() && 2 * sec + i < song.size(); ++i) song[2 * sec + i] += pad[i];
    for (std::size_t i = 0; i < voice.size() && 3 * sec + i < song.size(); ++i) song[3 * sec + i] += voice[i];
    return song;
}

/// A sustained centred bass note.
inline Stereo makeBass(int rate, double seconds, double hz = 55.0, double amplitude = 0.3) {
    const std::size_t frames = static_cast<std::size_t>(rate * seconds);
    Stereo out(frames * 2, 0.0f);
    for (std::size_t i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / rate;
        const float s = static_cast<float>(amplitude * (std::sin(2.0 * std::numbers::pi * hz * t) + 0.3 * std::sin(4.0 * std::numbers::pi * hz * t)));
        out[i * 2] = s;
        out[i * 2 + 1] = s;
    }
    return out;
}

inline Stereo makeNoise(int rate, double seconds, double amplitude = 0.2, unsigned seed = 4) {
    const std::size_t frames = static_cast<std::size_t>(rate * seconds);
    Stereo out(frames * 2, 0.0f);
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> n(-1.0f, 1.0f);
    for (float& v : out) v = static_cast<float>(amplitude) * n(rng);
    return out;
}

inline void mixInto(Stereo& dst, const Stereo& src, double gain = 1.0) {
    const std::size_t n = std::min(dst.size(), src.size());
    for (std::size_t i = 0; i < n; ++i) dst[i] += static_cast<float>(gain) * src[i];
}

/// Appends `part` to `whole`.
inline void append(Stereo& whole, const Stereo& part) { whole.insert(whole.end(), part.begin(), part.end()); }

}  // namespace lyric::testing
