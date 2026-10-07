#include "Lyric/core/AudioDecoder.hpp"
#include "Lyric/core/IInputStream.hpp"
#include "Lyric/core/InputStreams.hpp"
#include "support/WavWriter.hpp"
#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <numeric>
#include <vector>

using lyric::core::AudioDecoder;
using lyric::core::FileInputStream;
using lyric::core::IInputStream;
using lyric::core::MemoryInputStream;
using lyric::core::SeekOrigin;

namespace {

std::vector<std::uint8_t> countingBytes(std::size_t count) {
    std::vector<std::uint8_t> data(count);
    std::iota(data.begin(), data.end(), std::uint8_t{0});
    return data;
}

// Wraps another stream but (a) hands back at most `maxChunk` bytes per
// read - like a slow network - and optionally (b) refuses to seek, like a
// live stream.
class TrickleStream final : public IInputStream {
public:
    TrickleStream(std::unique_ptr<IInputStream> inner, std::size_t maxChunk, bool seekable)
        : inner_(std::move(inner)), maxChunk_(maxChunk), seekable_(seekable) {}

    std::size_t read(void* buffer, std::size_t byteCount) override {
        return inner_->read(buffer, std::min(byteCount, maxChunk_));
    }
    bool seek(std::int64_t offset, SeekOrigin origin) override {
        return seekable_ && inner_->seek(offset, origin);
    }
    std::int64_t tell() const override { return inner_->tell(); }
    std::int64_t getLength() const override { return seekable_ ? inner_->getLength() : -1; }
    bool isSeekable() const override { return seekable_; }
    std::string name() const override { return inner_->name(); }

private:
    std::unique_ptr<IInputStream> inner_;
    std::size_t maxChunk_;
    bool seekable_;
};

struct Decoded {
    bool ok = false;
    AudioDecoder::StreamInfo info;
    std::vector<float> samples;
};

Decoded decodeAll(IInputStream& stream) {
    Decoded result;
    AudioDecoder decoder;
    result.ok = decoder.decode(stream, result.info, [&](const float* data, int frames) {
        result.samples.insert(result.samples.end(), data,
                              data + static_cast<std::size_t>(frames) * static_cast<std::size_t>(result.info.channelCount));
    });
    return result;
}

} // namespace

// ------------------------------------------------------------ Memory

TEST(InputStreamTest, MemoryStreamReadsSequentiallyAndStopsAtTheEnd) {
    MemoryInputStream stream(countingBytes(10));
    std::uint8_t buffer[16] = {};

    EXPECT_EQ(stream.getLength(), 10);
    EXPECT_EQ(stream.tell(), 0);
    EXPECT_EQ(stream.read(buffer, 4), 4u);
    EXPECT_EQ(buffer[0], 0);
    EXPECT_EQ(buffer[3], 3);
    EXPECT_EQ(stream.tell(), 4);

    EXPECT_EQ(stream.read(buffer, 16), 6u);   // only 6 bytes were left
    EXPECT_EQ(buffer[5], 9);
    EXPECT_EQ(stream.read(buffer, 16), 0u);   // end of data
    EXPECT_EQ(stream.tell(), 10);
}

TEST(InputStreamTest, MemoryStreamSeeksFromAllThreeOrigins) {
    MemoryInputStream stream(countingBytes(100));
    std::uint8_t byte = 0;

    EXPECT_TRUE(stream.seek(50, SeekOrigin::Begin));
    stream.read(&byte, 1);
    EXPECT_EQ(byte, 50);

    EXPECT_TRUE(stream.seek(10, SeekOrigin::Current));   // position 51 -> 61
    stream.read(&byte, 1);
    EXPECT_EQ(byte, 61);

    EXPECT_TRUE(stream.seek(-1, SeekOrigin::End));
    stream.read(&byte, 1);
    EXPECT_EQ(byte, 99);

    EXPECT_TRUE(stream.seek(0, SeekOrigin::End));        // exactly at the end is allowed
    EXPECT_EQ(stream.read(&byte, 1), 0u);
}

TEST(InputStreamTest, SeekingOutsideTheDataFailsAndKeepsThePosition) {
    MemoryInputStream stream(countingBytes(10));
    ASSERT_TRUE(stream.seek(5));
    EXPECT_FALSE(stream.seek(-1, SeekOrigin::Begin));
    EXPECT_FALSE(stream.seek(11, SeekOrigin::Begin));
    EXPECT_FALSE(stream.seek(-6, SeekOrigin::Current));
    EXPECT_EQ(stream.tell(), 5);
}

TEST(InputStreamTest, EmptyMemoryStreamIsHandled) {
    MemoryInputStream stream({});
    std::uint8_t byte = 0;
    EXPECT_EQ(stream.getLength(), 0);
    EXPECT_EQ(stream.read(&byte, 1), 0u);
    EXPECT_TRUE(stream.seek(0));
}

// -------------------------------------------------------------- File

TEST(InputStreamTest, FileStreamBehavesLikeTheMemoryStream) {
    namespace fs = std::filesystem;
    const fs::path path = fs::temp_directory_path() / "lyric_stream_test.bin";
    lyric::testing::writeFile(path, countingBytes(200));

    auto stream = FileInputStream::open(path);
    ASSERT_NE(stream, nullptr);
    EXPECT_EQ(stream->getLength(), 200);
    EXPECT_EQ(stream->name(), "lyric_stream_test.bin");

    std::uint8_t buffer[8] = {};
    EXPECT_EQ(stream->read(buffer, 8), 8u);
    EXPECT_EQ(buffer[7], 7);
    EXPECT_EQ(stream->tell(), 8);

    EXPECT_TRUE(stream->seek(-4, SeekOrigin::End));
    EXPECT_EQ(stream->read(buffer, 8), 4u);               // hits the end...
    EXPECT_EQ(buffer[3], 199);
    EXPECT_EQ(stream->read(buffer, 8), 0u);

    EXPECT_TRUE(stream->seek(100));                       // ...and can still seek back afterwards
    EXPECT_EQ(stream->read(buffer, 1), 1u);
    EXPECT_EQ(buffer[0], 100);

    EXPECT_FALSE(stream->seek(201));
    EXPECT_EQ(stream->tell(), 101);

    stream.reset();
    fs::remove(path);
}

TEST(InputStreamTest, OpeningAMissingFileGivesNull) {
    EXPECT_EQ(FileInputStream::open("definitely/not/a/real/file.bin"), nullptr);
}

// ------------------------------------------------- Decoder integration

TEST(InputStreamTest, DecodingFromMemoryMatchesDecodingFromAFile) {
    namespace fs = std::filesystem;
    const auto samples = lyric::testing::makeSineSamples(440.0, 0.5, 8000, 1.0, 2);
    const auto wav = lyric::testing::makeWavBytes(samples, 8000, 2);
    const fs::path path = fs::temp_directory_path() / "lyric_stream_decode.wav";
    lyric::testing::writeFile(path, wav);

    // Path-based API (goes through FileInputStream internally).
    Decoded fromFile;
    {
        AudioDecoder decoder;
        fromFile.ok = decoder.decode(path.string(), fromFile.info, [&](const float* data, int frames) {
            fromFile.samples.insert(fromFile.samples.end(), data, data + frames * 2);
        });
    }

    // Stream-based API with the same bytes held in memory.
    MemoryInputStream memory(wav, "tone.wav");
    const Decoded fromMemory = decodeAll(memory);

    ASSERT_TRUE(fromFile.ok);
    ASSERT_TRUE(fromMemory.ok);
    EXPECT_EQ(fromMemory.info.sampleRate, 8000);
    EXPECT_EQ(fromMemory.info.channelCount, 2);
    EXPECT_EQ(fromMemory.samples.size(), samples.size());
    EXPECT_EQ(fromMemory.samples, fromFile.samples);

    // And the decoded audio really is the tone we wrote (16-bit rounding only).
    ASSERT_EQ(fromMemory.samples.size(), samples.size());
    for (std::size_t i = 0; i < samples.size(); i += 97) {
        EXPECT_NEAR(fromMemory.samples[i], samples[i], 1e-3);
    }
    fs::remove(path);
}

TEST(InputStreamTest, DecodesFromAStreamThatReturnsTinyChunks) {
    const auto wav = lyric::testing::makeWavBytes(lyric::testing::makeSineSamples(440.0, 0.5, 8000, 0.5, 1), 8000, 1);

    MemoryInputStream reference(wav, "tone.wav");
    const Decoded expected = decodeAll(reference);

    TrickleStream slow(std::make_unique<MemoryInputStream>(wav, "tone.wav"), 7, true);
    const Decoded actual = decodeAll(slow);

    ASSERT_TRUE(actual.ok);
    EXPECT_EQ(actual.samples, expected.samples);
}

TEST(InputStreamTest, DecodesWavFromAStreamThatCannotSeek) {
    const auto wav = lyric::testing::makeWavBytes(lyric::testing::makeSineSamples(440.0, 0.5, 8000, 0.5, 1), 8000, 1);

    MemoryInputStream reference(wav, "tone.wav");
    const Decoded expected = decodeAll(reference);

    TrickleStream live(std::make_unique<MemoryInputStream>(wav, "tone.wav"), 1024, false);
    const Decoded actual = decodeAll(live);

    ASSERT_TRUE(actual.ok);
    EXPECT_EQ(actual.samples.size(), expected.samples.size());
}

TEST(InputStreamTest, GarbageBytesFailCleanly) {
    MemoryInputStream junk(countingBytes(5000), "junk.mp3");
    const Decoded result = decodeAll(junk);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.samples.empty());
}

TEST(InputStreamTest, OneDecoderObjectCanBeReused) {
    const auto wav = lyric::testing::makeWavBytes(lyric::testing::makeSineSamples(440.0, 0.5, 8000, 0.25, 1), 8000, 1);
    AudioDecoder decoder;
    for (int round = 0; round < 3; ++round) {
        MemoryInputStream stream(wav, "tone.wav");
        AudioDecoder::StreamInfo info;
        std::size_t total = 0;
        EXPECT_TRUE(decoder.decode(stream, info, [&](const float*, int frames) {
            total += static_cast<std::size_t>(frames);
        }));
        EXPECT_EQ(total, 2000u);
    }
}
