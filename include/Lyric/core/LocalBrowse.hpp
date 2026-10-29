#pragma once

#include "Lyric/core/LibraryDatabase.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lyric::core {

/// True if `path` is `folder` itself or lies anywhere below it. Compares whole path
/// components (so "/music2/a.mp3" is not under "/music"), treats '/' and '\\' alike and
/// ignores the case of ASCII letters (Windows paths).
bool isUnderFolder(const std::string& path, const std::string& folder);

/// The last component of a folder path ("D:\\Music\\Rock" -> "Rock"; a drive root gives "D:").
std::string folderLeafName(const std::string& folder);

/// One entry of the "where is it stored" view of a music folder.
struct FolderGroup {
    std::string name;            ///< what to call it (the sub-folder's name)
    std::string path;            ///< the folder (a sub-folder of the root, or the root itself)
    int trackCount = 0;
    std::string firstTrackPath;  ///< a song to take the cover picture from
    bool recursive = true;       ///< false: only the songs directly in `path`, not those in sub-folders
};

/// Groups the songs under `root` by the sub-folder directly below it. Songs lying directly
/// in `root` form one extra group (recursive = false) listed first. Songs outside `root` are
/// ignored. Groups are sorted by name (case-insensitive).
std::vector<FolderGroup> groupTracksByFolder(const std::string& root, const std::vector<LibraryTrack>& tracks);

/// Songs the listener has not played yet, favouring artists they play a lot, at most two per
/// artist, in an order that is stable for one `seed` (use the date to get a new list each day).
/// With no listening history at all it is a plain seeded shuffle of the library.
std::vector<LibraryTrack> pickSuggestions(const std::vector<LibraryTrack>& all, std::size_t count, std::uint64_t seed);

} // namespace lyric::core
