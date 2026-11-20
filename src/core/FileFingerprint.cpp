#include "Lyric/core/FileFingerprint.hpp"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

namespace lyric::core {

std::string fileFingerprint(const std::string& path) {
    std::error_code ec;
    const std::uintmax_t size = std::filesystem::file_size(std::filesystem::path(path), ec);
    if (ec) {
        return {};
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    constexpr std::size_t kChunk = 16 * 1024;
    std::uint64_t hash = 1469598103934665603ull;  // FNV-1a
    auto mix = [&](const char* data, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) {
            hash ^= static_cast<unsigned char>(data[i]);
            hash *= 1099511628211ull;
        }
    };
    const std::uintmax_t offsets[3] = {0, size > kChunk * 2 ? size / 2 - kChunk / 2 : 0, size > kChunk ? size - kChunk : 0};
    std::vector<char> buffer(kChunk);
    for (const std::uintmax_t at : offsets) {
        in.clear();
        in.seekg(static_cast<std::streamoff>(at));
        in.read(buffer.data(), static_cast<std::streamsize>(kChunk));
        mix(buffer.data(), static_cast<std::size_t>(in.gcount()));
    }
    char text[48];
    std::snprintf(text, sizeof text, "%llx-%llx", static_cast<unsigned long long>(size), static_cast<unsigned long long>(hash));
    return text;
}

}  // namespace lyric::core
