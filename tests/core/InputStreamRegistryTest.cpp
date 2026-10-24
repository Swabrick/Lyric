// The stream registry: the seam where HLS / HTTP / torrent sources plug in later.

#include "Lyric/core/InputStreamRegistry.hpp"
#include "Lyric/core/InputStreams.hpp"
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

using lyric::core::InputStreamRegistry;
using lyric::core::MemoryInputStream;

namespace {
std::string makeFile(const std::string& name, const std::string& content) {
    const auto path = std::filesystem::temp_directory_path() / name;
    std::ofstream(path, std::ios::binary) << content;
    return path.string();
}
std::string readAll(lyric::core::IInputStream& s) {
    std::string out(static_cast<std::size_t>(s.getLength()), '\0');
    out.resize(s.read(out.data(), out.size()));
    return out;
}
} // namespace

TEST(InputStreamRegistryTest, AlwaysKnowsLocalFiles) {
    InputStreamRegistry registry;
    EXPECT_TRUE(registry.hasScheme("file"));
    EXPECT_TRUE(registry.hasScheme("FILE"));
    EXPECT_EQ(registry.schemes(), std::vector<std::string>{"file"});
}

TEST(InputStreamRegistryTest, OpensAPlainPath) {
    InputStreamRegistry registry;
    auto stream = registry.open(makeFile("lyric_reg_plain.bin", "hello world"));
    ASSERT_NE(stream, nullptr);
    EXPECT_EQ(readAll(*stream), "hello world");
}

TEST(InputStreamRegistryTest, OpensAFileUriWithEscapes) {
    InputStreamRegistry registry;
    const std::string path = makeFile("lyric reg uri.bin", "abc");
    // Lenient: a space that was not escaped still opens the file...
    auto lenient = registry.open("file://" + std::string(path[0] == '/' ? "" : "/") + std::filesystem::path(path).generic_string());
    ASSERT_NE(lenient, nullptr);
    EXPECT_EQ(readAll(*lenient), "abc");
    // ...and the properly escaped form (%20) is decoded.
    std::string escaped = std::filesystem::path(path).generic_string();
    for (std::size_t i = 0; (i = escaped.find(' ', i)) != std::string::npos; i += 3) {
        escaped.replace(i, 1, "%20");
    }
    auto ok = registry.open("file://" + std::string(escaped[0] == '/' ? "" : "/") + escaped);
    ASSERT_NE(ok, nullptr);
    EXPECT_EQ(readAll(*ok), "abc");
}

TEST(InputStreamRegistryTest, AMissingFileGivesNull) {
    InputStreamRegistry registry;
    EXPECT_EQ(registry.open("/no/such/file.mp3"), nullptr);
}

TEST(InputStreamRegistryTest, AnUnknownSchemeGivesNull) {
    InputStreamRegistry registry;
    EXPECT_EQ(registry.open("http://example.com/stream.m3u8"), nullptr);
    EXPECT_FALSE(registry.hasScheme("http"));
}

TEST(InputStreamRegistryTest, ANewSchemeCanBePluggedInWithoutTouchingTheEngine) {
    InputStreamRegistry registry;
    registry.registerScheme("memo", [](const std::string& uri) -> std::unique_ptr<lyric::core::IInputStream> {
        const std::string text = uri.substr(7);  // everything after "memo://"
        return std::make_unique<MemoryInputStream>(std::vector<std::uint8_t>(text.begin(), text.end()), uri);
    });
    EXPECT_TRUE(registry.hasScheme("memo"));
    EXPECT_EQ(registry.schemes(), (std::vector<std::string>{"file", "memo"}));
    auto stream = registry.open("MEMO://streamed bytes");
    ASSERT_NE(stream, nullptr);
    EXPECT_EQ(readAll(*stream), "streamed bytes");
}

TEST(InputStreamRegistryTest, ASchemeCanBeReplaced) {
    InputStreamRegistry registry;
    registry.registerScheme("file", [](const std::string&) { return std::unique_ptr<lyric::core::IInputStream>(); });
    EXPECT_EQ(registry.open(makeFile("lyric_reg_replace.bin", "x")), nullptr);
}

TEST(InputStreamRegistryTest, SchemeParsingIgnoresWindowsDriveLetters) {
    EXPECT_EQ(InputStreamRegistry::schemeOf("C:\\Music\\a.mp3"), "");
    EXPECT_EQ(InputStreamRegistry::schemeOf("C:/Music/a.mp3"), "");
    EXPECT_EQ(InputStreamRegistry::schemeOf("/home/x/a.mp3"), "");
    EXPECT_EQ(InputStreamRegistry::schemeOf("HTTPS://host/x"), "https");
    EXPECT_EQ(InputStreamRegistry::schemeOf("rtsp+tcp://h"), "rtsp+tcp");
    EXPECT_EQ(InputStreamRegistry::schemeOf("://nothing"), "");
}
