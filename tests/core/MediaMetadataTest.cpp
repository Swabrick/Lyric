// Metadata tests build real tagged files: a WAV carrying an ID3v2.4 tag in an
// "id3 " chunk (title, artist, album, year, track, genre, lyrics, cover art),
// so the actual FFmpeg tag-reading path is exercised, not a mock.

#include "Lyric/core/Lyrics.hpp"
#include "Lyric/core/MediaMetadata.hpp"
#include "support/SyntheticMusic.hpp"
#include "support/WavWriter.hpp"
#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using lyric::core::readCoverArt;
using lyric::core::readMetadata;

namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

constexpr int kRate = 8000;

void append(Bytes& out, const std::string& text) {
    out.insert(out.end(), text.begin(), text.end());
}

void appendLe32(Bytes& out, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<std::uint8_t>((value >> (8 * i)) & 0xFF));
    }
}

void appendSynchsafe(Bytes& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>((value >> 21) & 0x7F));
    out.push_back(static_cast<std::uint8_t>((value >> 14) & 0x7F));
    out.push_back(static_cast<std::uint8_t>((value >> 7) & 0x7F));
    out.push_back(static_cast<std::uint8_t>(value & 0x7F));
}

Bytes id3Frame(const std::string& id, const Bytes& payload) {
    Bytes frame;
    append(frame, id);
    appendSynchsafe(frame, static_cast<std::uint32_t>(payload.size()));
    frame.push_back(0);
    frame.push_back(0);
    frame.insert(frame.end(), payload.begin(), payload.end());
    return frame;
}

Bytes textFrame(const std::string& id, const std::string& text) {
    Bytes payload{0x03};  // UTF-8
    append(payload, text);
    return id3Frame(id, payload);
}

Bytes lyricsFrame(const std::string& text) {
    Bytes payload{0x03};
    append(payload, "eng");
    payload.push_back(0);  // empty content descriptor
    append(payload, text);
    return id3Frame("USLT", payload);
}

Bytes pictureFrame(const Bytes& image) {
    Bytes payload{0x00};
    append(payload, "image/jpeg");
    payload.push_back(0);
    payload.push_back(0x03);  // front cover
    payload.push_back(0);     // empty description
    payload.insert(payload.end(), image.begin(), image.end());
    return id3Frame("APIC", payload);
}

Bytes id3Tag(const std::vector<Bytes>& frames) {
    Bytes body;
    for (const Bytes& frame : frames) {
        body.insert(body.end(), frame.begin(), frame.end());
    }
    Bytes tag;
    append(tag, "ID3");
    tag.push_back(4);  // v2.4
    tag.push_back(0);
    tag.push_back(0);  // flags
    appendSynchsafe(tag, static_cast<std::uint32_t>(body.size()));
    tag.insert(tag.end(), body.begin(), body.end());
    return tag;
}

// Inserts an "id3 " chunk just before the "data" chunk of a canonical 44-byte-header WAV.
Bytes withId3Chunk(Bytes wav, const Bytes& tag) {
    EXPECT_EQ(std::string(wav.begin() + 36, wav.begin() + 40), "data");
    Bytes chunk;
    append(chunk, "id3 ");
    appendLe32(chunk, static_cast<std::uint32_t>(tag.size()));
    chunk.insert(chunk.end(), tag.begin(), tag.end());
    if (tag.size() % 2 != 0) {
        chunk.push_back(0);  // RIFF chunks are padded to an even length
    }
    wav.insert(wav.begin() + 36, chunk.begin(), chunk.end());
    const auto riffSize = static_cast<std::uint32_t>(wav.size() - 8);
    for (int i = 0; i < 4; ++i) {
        wav[4 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((riffSize >> (8 * i)) & 0xFF);
    }
    return wav;
}

Bytes plainWav(double seconds = 1.0) {
    return lyric::testing::makeWavBytes(lyric::testing::makeSineSamples(440.0, 0.3, kRate, seconds, 1), kRate, 1);
}

const Bytes kFakeJpeg = {0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 'J', 'F', 'I', 'F', 0x00, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0xFF, 0xD9};

struct TempFolder {
    fs::path dir;
    explicit TempFolder(const std::string& name) : dir(fs::temp_directory_path() / name) {
        fs::remove_all(dir);
        fs::create_directories(dir);
    }
    ~TempFolder() { fs::remove_all(dir); }
    std::string write(const std::string& fileName, const Bytes& bytes) const {
        const fs::path path = dir / fileName;
        std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()),
                                                    static_cast<std::streamsize>(bytes.size()));
        return path.string();
    }
};

} // namespace

TEST(MediaMetadataTest, ReadsTheCommonTags) {
    TempFolder folder("lyric_meta_tags");
    const auto path = folder.write(
        "song.wav",
        withId3Chunk(plainWav(2.0), id3Tag({textFrame("TIT2", "Synthwave Rising"), textFrame("TPE1", "Modern & Sleek Design"),
                                             textFrame("TALB", "Lantier"), textFrame("TPE2", "Lantier Band"),
                                             textFrame("TDRC", "2024-05-17"), textFrame("TRCK", "3/12"),
                                             textFrame("TCON", "Synthwave")})));

    const auto meta = readMetadata(path);
    ASSERT_TRUE(meta);
    EXPECT_EQ(meta->title, "Synthwave Rising");
    EXPECT_EQ(meta->artist, "Modern & Sleek Design");
    EXPECT_EQ(meta->album, "Lantier");
    EXPECT_EQ(meta->albumArtist, "Lantier Band");
    EXPECT_EQ(meta->genre, "Synthwave");
    EXPECT_EQ(meta->year, 2024);
    EXPECT_EQ(meta->trackNumber, 3);
    EXPECT_NEAR(meta->durationSeconds, 2.0, 0.05);
    EXPECT_FALSE(meta->hasEmbeddedCoverArt);
}

TEST(MediaMetadataTest, KeepsUnicodeTagsIntact) {
    TempFolder folder("lyric_meta_unicode");
    const auto path = folder.write(
        "song.wav", withId3Chunk(plainWav(), id3Tag({textFrame("TIT2", "Café del Mar – 夜に駆ける"),
                                                    textFrame("TPE1", "Beyoncé")})));
    const auto meta = readMetadata(path);
    ASSERT_TRUE(meta);
    EXPECT_EQ(meta->title, "Café del Mar – 夜に駆ける");
    EXPECT_EQ(meta->artist, "Beyoncé");
}

TEST(MediaMetadataTest, AnUntaggedFileUsesItsFileNameAsTheTitle) {
    TempFolder folder("lyric_meta_untagged");
    const auto path = folder.write("My Favourite Song.wav", plainWav(1.5));
    const auto meta = readMetadata(path);
    ASSERT_TRUE(meta);
    EXPECT_EQ(meta->title, "My Favourite Song");
    EXPECT_TRUE(meta->artist.empty());
    EXPECT_TRUE(meta->album.empty());
    EXPECT_EQ(meta->year, 0);
    EXPECT_EQ(meta->trackNumber, 0);
    EXPECT_NEAR(meta->durationSeconds, 1.5, 0.05);
}

TEST(MediaMetadataTest, ReadsEmbeddedLyricsAndTheyParseAsSyncedLyrics) {
    TempFolder folder("lyric_meta_lyrics");
    const auto path = folder.write(
        "song.wav", withId3Chunk(plainWav(), id3Tag({textFrame("TIT2", "T"),
                                                    lyricsFrame("[00:01.00]In every beat\n[00:03.00]I find my way\n")})));
    const auto meta = readMetadata(path);
    ASSERT_TRUE(meta);
    EXPECT_FALSE(meta->embeddedLyrics.empty());

    const auto lyrics = lyric::core::loadLyricsForTrack(path, meta->embeddedLyrics);
    ASSERT_TRUE(lyrics);
    EXPECT_TRUE(lyrics->synced);
    ASSERT_EQ(lyrics->lines.size(), 2u);
    EXPECT_EQ(lyrics->lines[1].text, "I find my way");
}

TEST(MediaMetadataTest, ReadsEmbeddedCoverArtBytesAndType) {
    TempFolder folder("lyric_meta_cover");
    const auto path = folder.write("song.wav", withId3Chunk(plainWav(), id3Tag({textFrame("TIT2", "T"), pictureFrame(kFakeJpeg)})));

    const auto meta = readMetadata(path);
    ASSERT_TRUE(meta);
    EXPECT_TRUE(meta->hasEmbeddedCoverArt);

    const auto art = readCoverArt(path);
    ASSERT_TRUE(art);
    EXPECT_EQ(art->bytes, kFakeJpeg);
    EXPECT_EQ(art->mimeType, "image/jpeg");
}

TEST(MediaMetadataTest, EmbeddedArtBeatsAFolderImage) {
    TempFolder folder("lyric_meta_embedded_wins");
    const auto path = folder.write("song.wav", withId3Chunk(plainWav(), id3Tag({pictureFrame(kFakeJpeg)})));
    folder.write("cover.jpg", Bytes{1, 2, 3});
    const auto art = readCoverArt(path);
    ASSERT_TRUE(art);
    EXPECT_EQ(art->bytes, kFakeJpeg);
}

TEST(MediaMetadataTest, FallsBackToAFolderImageWhenNothingIsEmbedded) {
    TempFolder folder("lyric_meta_folder_art");
    const auto path = folder.write("song.wav", plainWav());
    folder.write("Cover.JPG", Bytes{9, 8, 7, 6});  // case-insensitive match

    const auto art = readCoverArt(path);
    ASSERT_TRUE(art);
    EXPECT_EQ(art->bytes, (Bytes{9, 8, 7, 6}));
    EXPECT_EQ(art->mimeType, "image/jpeg");
}

TEST(MediaMetadataTest, PrefersCoverOverFolderWhenSeveralFolderImagesExist) {
    TempFolder folder("lyric_meta_folder_rank");
    const auto path = folder.write("song.wav", plainWav());
    folder.write("folder.png", Bytes{2, 2, 2});
    folder.write("cover.png", Bytes{1, 1, 1});
    folder.write("holiday-photo.jpg", Bytes{5, 5, 5});  // not an artwork name: must be ignored

    const auto art = readCoverArt(path);
    ASSERT_TRUE(art);
    EXPECT_EQ(art->bytes, (Bytes{1, 1, 1}));
    EXPECT_EQ(art->mimeType, "image/png");
}

TEST(MediaMetadataTest, NoArtworkAnywhereGivesNothing) {
    TempFolder folder("lyric_meta_no_art");
    const auto path = folder.write("song.wav", plainWav());
    folder.write("notes.txt", Bytes{'h', 'i'});
    EXPECT_FALSE(readCoverArt(path));
}

TEST(MediaMetadataTest, MissingAndNonMediaFilesAreRejectedCleanly) {
    TempFolder folder("lyric_meta_bad");
    EXPECT_FALSE(readMetadata((folder.dir / "nope.mp3").string()));
    EXPECT_FALSE(readCoverArt((folder.dir / "nope.mp3").string()));

    const auto text = folder.write("notes.wav", Bytes{'n', 'o', 't', ' ', 'a', 'u', 'd', 'i', 'o', '!', '!', '!'});
    EXPECT_FALSE(readMetadata(text));
}
