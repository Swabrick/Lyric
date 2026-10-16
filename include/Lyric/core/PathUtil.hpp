#pragma once

#include <filesystem>
#include <string>

namespace lyric::core {

// Every file path that crosses an engine API as a std::string is UTF-8, on every
// platform. std::filesystem::path(std::string) would instead read it in the
// system's ANSI code page on Windows, which mangles any character outside it
// (accents in another language, CJK, emoji...). These two functions are the only
// places the conversion is done, so the rule is kept in one spot.
//
// (SQLite and FFmpeg already take UTF-8 paths on Windows, so strings can go to
// them unchanged.)

inline std::filesystem::path pathFromUtf8(const std::string& utf8) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

inline std::string pathToUtf8(const std::filesystem::path& path) {
    const std::u8string u8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

} // namespace lyric::core
