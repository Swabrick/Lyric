#pragma once
// Builds small WAV files carrying an ID3v2.4 tag, for tests that need real tagged audio.

#include "support/SyntheticMusic.hpp"
#include "support/WavWriter.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace lyric::testing {

struct TagSpec {
    std::string title;
    std::string artist;
    std::string album;
    std::string albumArtist{};
    int year = 0;
    int track = 0;
    double seconds = 1.0;
    double frequency = 440.0;
    std::vector<std::uint8_t> picture{};  // optional embedded cover (JPEG/PNG bytes)
};

namespace detail {
using Bytes = std::vector<std::uint8_t>;
inline void put(Bytes& o, const std::string& s) { o.insert(o.end(), s.begin(), s.end()); }
inline void synchsafe(Bytes& o, std::uint32_t v) {
    o.push_back((v >> 21) & 0x7F);
    o.push_back((v >> 14) & 0x7F);
    o.push_back((v >> 7) & 0x7F);
    o.push_back(v & 0x7F);
}
inline Bytes frame(const std::string& id, const Bytes& payload) {
    Bytes f;
    put(f, id);
    synchsafe(f, static_cast<std::uint32_t>(payload.size()));
    f.push_back(0);
    f.push_back(0);
    f.insert(f.end(), payload.begin(), payload.end());
    return f;
}
inline Bytes textFrame(const std::string& id, const std::string& text) {
    Bytes p{3};  // UTF-8
    put(p, text);
    return frame(id, p);
}
} // namespace detail

/// A mono 8 kHz sine WAV with the tags in `spec` embedded.
inline std::vector<std::uint8_t> makeTaggedWav(const TagSpec& spec) {
    using namespace detail;
    constexpr int kRate = 8000;
    Bytes wav = makeWavBytes(makeSineSamples(spec.frequency, 0.3, kRate, spec.seconds, 1), kRate, 1);

    std::vector<Bytes> frames;
    if (!spec.title.empty()) frames.push_back(textFrame("TIT2", spec.title));
    if (!spec.artist.empty()) frames.push_back(textFrame("TPE1", spec.artist));
    if (!spec.album.empty()) frames.push_back(textFrame("TALB", spec.album));
    if (!spec.albumArtist.empty()) frames.push_back(textFrame("TPE2", spec.albumArtist));
    if (spec.year > 0) frames.push_back(textFrame("TDRC", std::to_string(spec.year)));
    if (spec.track > 0) frames.push_back(textFrame("TRCK", std::to_string(spec.track)));
    if (!spec.picture.empty()) {
        Bytes p{0};
        put(p, "image/jpeg");
        p.push_back(0);
        p.push_back(3);
        p.push_back(0);
        p.insert(p.end(), spec.picture.begin(), spec.picture.end());
        frames.push_back(frame("APIC", p));
    }
    if (frames.empty()) {
        return wav;
    }

    Bytes body;
    for (const Bytes& f : frames) body.insert(body.end(), f.begin(), f.end());
    Bytes tag;
    put(tag, "ID3");
    tag.push_back(4);
    tag.push_back(0);
    tag.push_back(0);
    synchsafe(tag, static_cast<std::uint32_t>(body.size()));
    tag.insert(tag.end(), body.begin(), body.end());

    Bytes chunk;
    put(chunk, "id3 ");
    for (int i = 0; i < 4; ++i) chunk.push_back((tag.size() >> (8 * i)) & 0xFF);
    chunk.insert(chunk.end(), tag.begin(), tag.end());
    if (tag.size() % 2) chunk.push_back(0);
    wav.insert(wav.begin() + 36, chunk.begin(), chunk.end());
    const auto riffSize = static_cast<std::uint32_t>(wav.size() - 8);
    for (int i = 0; i < 4; ++i) wav[4 + static_cast<std::size_t>(i)] = (riffSize >> (8 * i)) & 0xFF;
    return wav;
}

/// Writes a tagged WAV to `path` (creating folders) and returns the path as UTF-8.
inline std::string writeTaggedWav(const std::filesystem::path& path, const TagSpec& spec) {
    std::filesystem::create_directories(path.parent_path());
    const auto bytes = makeTaggedWav(spec);
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()),
                                                static_cast<std::streamsize>(bytes.size()));
    const std::u8string u8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

} // namespace lyric::testing
