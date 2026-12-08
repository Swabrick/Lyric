#pragma once

// Local backup and restore (PRD FR-OB-03, FR-OB-04): one file with the library (songs' tags, likes, playlists, play
// counts, taste exclusions) and the app's sound settings. Never any audio. The file carries its own checksum, so a
// damaged or cut-short file is refused before anything is changed.
//
// File layout:   LYRICBACKUP 1\n  <header json>\n  <file bytes, one after the other>  CRC <8 hex digits>\n
// The checksum covers everything before the last line.

#include "Lyric/core/LibraryDatabase.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace lyric_mobile {

struct BackupFile {
    std::string name;
    std::string bytes;
};

struct BackupInfo {
    std::int64_t createdAt = 0;  // seconds since 1970
    int songs = 0;
    int playlists = 0;
    int liked = 0;
    std::vector<std::pair<std::string, std::size_t>> files;  // name and size of each file inside
};

std::uint32_t crc32(const std::string& bytes);

/// Writes the container (to a temporary file first, then renamed). False with a reason in `error`.
bool writeBackupFile(const std::string& path, const BackupInfo& info, const std::vector<BackupFile>& files,
                     std::string& error);

/// Reads and checks a container. Nothing is returned unless the whole file is intact.
bool readBackupFile(const std::string& path, BackupInfo& info, std::vector<BackupFile>& files, std::string& error);

/// The JSON interface (lyric_backup_call):
///   {"op":"create","path":"...","extras":{"sound.json":"<text>"},"now":<seconds, optional>}
///        -> {"ok":true,"bytes":N,"songs":N,"playlists":N}
///   {"op":"inspect","path":"..."} -> {"ok":true,"createdAt":N,"songs":N,"playlists":N,"liked":N,"files":["..."]}
///   {"op":"restore","path":"..."} -> {"ok":true,"songs":N,"playlists":N,"extras":{"sound.json":"<text>"}}
/// A restore replaces the library in place. Songs that are not on this phone show as unavailable after the next
/// scan, which also recognises files that moved.
std::string backupCall(lyric::core::LibraryDatabase& db, const std::string& requestJson);

}  // namespace lyric_mobile
