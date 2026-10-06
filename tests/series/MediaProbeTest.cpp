#include "Lyric/series/MediaProbe.hpp"
#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

using lyric::series::probeMedia;

namespace {

void writeLittleEndian(std::ofstream& out, std::uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) {
        out.put(static_cast<char>((value >> (8 * i)) & 0xFF));
    }
}

// Writes a tiny valid PCM WAV file: 16-bit, `channels`, `sampleRate`,
// `frames` frames of silence. Lets us test the real FFmpeg probing path
// without shipping a binary media file in the repo.
void writeSilentWav(const std::filesystem::path& path, int channels, int sampleRate, int frames) {
    const std::uint32_t dataBytes = static_cast<std::uint32_t>(frames * channels * 2);
    std::ofstream out(path, std::ios::binary);
    out.write("RIFF", 4);
    writeLittleEndian(out, 36 + dataBytes, 4);
    out.write("WAVEfmt ", 8);
    writeLittleEndian(out, 16, 4);                                           // fmt chunk size
    writeLittleEndian(out, 1, 2);                                            // PCM
    writeLittleEndian(out, static_cast<std::uint32_t>(channels), 2);
    writeLittleEndian(out, static_cast<std::uint32_t>(sampleRate), 4);
    writeLittleEndian(out, static_cast<std::uint32_t>(sampleRate * channels * 2), 4);  // byte rate
    writeLittleEndian(out, static_cast<std::uint32_t>(channels * 2), 2);     // block align
    writeLittleEndian(out, 16, 2);                                           // bits per sample
    out.write("data", 4);
    writeLittleEndian(out, dataBytes, 4);
    for (std::uint32_t i = 0; i < dataBytes; ++i) {
        out.put('\0');
    }
}

} // namespace

TEST(MediaProbeTest, ReadsAudioFormatFromAWavFile) {
    namespace fs = std::filesystem;
    const fs::path path = fs::temp_directory_path() / "lyric_probe_test.wav";
    writeSilentWav(path, 2, 8000, 8000);  // exactly 1 second, stereo

    const auto info = probeMedia(path.string());
    ASSERT_TRUE(info.has_value());
    EXPECT_FALSE(info->hasVideo);
    EXPECT_TRUE(info->hasAudio);
    EXPECT_EQ(info->audioCodec, "pcm_s16le");
    EXPECT_EQ(info->audioChannels, 2);
    EXPECT_EQ(info->audioSampleRate, 8000);
    EXPECT_NEAR(info->durationSeconds, 1.0, 0.05);

    fs::remove(path);
}

TEST(MediaProbeTest, ReturnsNulloptForMissingFile) {
    EXPECT_FALSE(probeMedia("definitely/not/a/real/file.mkv").has_value());
}

TEST(MediaProbeTest, ReturnsNulloptForNonMediaFile) {
    namespace fs = std::filesystem;
    const fs::path path = fs::temp_directory_path() / "lyric_probe_not_media.mkv";
    std::ofstream(path) << "this is plain text, not a video";
    EXPECT_FALSE(probeMedia(path.string()).has_value());
    fs::remove(path);
}
