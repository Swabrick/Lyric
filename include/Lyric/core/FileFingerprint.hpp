#pragma once

#include <string>

namespace lyric::core {

/// A cheap identity for the CONTENT of a file: its size and a hash of three 16 KB samples (start, middle, end).
/// Moving, renaming or copying a file, or touching its modification time, does not change it; changing the audio
/// does (with overwhelming likelihood). Empty when the file cannot be read.
std::string fileFingerprint(const std::string& path);

}  // namespace lyric::core
