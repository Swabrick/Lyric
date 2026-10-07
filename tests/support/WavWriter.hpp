#pragma once

// Test helper: builds a tiny valid 16-bit PCM WAV file in memory, so tests
// can exercise the real FFmpeg decode path without shipping binary media
// files in the repository.

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <vector>

namespace lyric::testing {

inline void appendLittleEndian(std::vector<std::uint8_t>& out, std::uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) {
        out.push_back(static_cast<std::uint8_t>((value >> (8 * i)) & 0xFF));
    }
}

inline void appendText(std::vector<std::uint8_t>& out, const char* text) {
    for (; *text != '\0'; ++text) {
        out.push_back(static_cast<std::uint8_t>(*text));
    }
}

/// `interleaved` holds frames * channels samples in -1..1.
inline std::vector<std::uint8_t> makeWavBytes(const std::vector<float>& interleaved, int sampleRate,
                                              int channels) {
    const auto dataBytes = static_cast<std::uint32_t>(interleaved.size() * 2);
    std::vector<std::uint8_t> out;
    appendText(out, "RIFF");
    appendLittleEndian(out, 36 + dataBytes, 4);
    appendText(out, "WAVEfmt ");
    appendLittleEndian(out, 16, 4);
    appendLittleEndian(out, 1, 2);  // PCM
    appendLittleEndian(out, static_cast<std::uint32_t>(channels), 2);
    appendLittleEndian(out, static_cast<std::uint32_t>(sampleRate), 4);
    appendLittleEndian(out, static_cast<std::uint32_t>(sampleRate * channels * 2), 4);
    appendLittleEndian(out, static_cast<std::uint32_t>(channels * 2), 2);
    appendLittleEndian(out, 16, 2);
    appendText(out, "data");
    appendLittleEndian(out, dataBytes, 4);
    for (float sample : interleaved) {
        const auto value = static_cast<std::int16_t>(std::lround(sample * 32767.0f));
        appendLittleEndian(out, static_cast<std::uint16_t>(value), 2);
    }
    return out;
}

inline std::vector<float> makeSineSamples(double frequency, double amplitude, int sampleRate,
                                          double seconds, int channels) {
    const auto frames = static_cast<std::size_t>(sampleRate * seconds);
    std::vector<float> samples(frames * static_cast<std::size_t>(channels));
    for (std::size_t i = 0; i < frames; ++i) {
        const auto value = static_cast<float>(
            amplitude * std::sin(2.0 * std::numbers::pi * frequency * static_cast<double>(i) / sampleRate));
        for (int c = 0; c < channels; ++c) {
            samples[i * static_cast<std::size_t>(channels) + static_cast<std::size_t>(c)] = value;
        }
    }
    return samples;
}

inline void writeFile(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

} // namespace lyric::testing
