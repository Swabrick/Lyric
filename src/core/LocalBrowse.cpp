#include "Lyric/core/LocalBrowse.hpp"

#include <algorithm>
#include <map>
#include <unordered_map>

namespace lyric::core {

namespace {

char lowerAscii(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool isSeparator(char c) {
    return c == '/' || c == '\\';
}

bool sameChar(char a, char b) {
    if (isSeparator(a) && isSeparator(b)) {
        return true;
    }
    return lowerAscii(a) == lowerAscii(b);
}

/// The length of `folder` without trailing separators ("D:\\Music\\" -> 8). A bare root ("/") keeps 1.
std::size_t trimmedLength(const std::string& folder) {
    std::size_t n = folder.size();
    while (n > 1 && isSeparator(folder[n - 1])) {
        --n;
    }
    return n;
}

std::string lowerCopy(std::string s) {
    for (char& c : s) {
        c = lowerAscii(c);
    }
    return s;
}

std::uint64_t mix(std::uint64_t x) {  // splitmix64
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

std::uint64_t hashPath(const std::string& s) {  // FNV-1a: stable across runs and platforms
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) {
        h = (h ^ c) * 1099511628211ull;
    }
    return h;
}

} // namespace

bool isUnderFolder(const std::string& path, const std::string& folder) {
    const std::size_t n = trimmedLength(folder);
    if (n == 0 || path.size() < n) {
        return false;
    }
    for (std::size_t i = 0; i < n; ++i) {
        if (!sameChar(path[i], folder[i])) {
            return false;
        }
    }
    if (path.size() == n) {
        return true;  // the folder itself
    }
    // A bare root such as "/" or "C:\\" already ends in a separator.
    return isSeparator(path[n]) || isSeparator(folder[n - 1]);
}

std::string folderLeafName(const std::string& folder) {
    const std::size_t n = trimmedLength(folder);
    std::size_t start = n;
    while (start > 0 && !isSeparator(folder[start - 1])) {
        --start;
    }
    const std::string leaf = folder.substr(start, n - start);
    return leaf.empty() ? folder.substr(0, n) : leaf;
}

std::vector<FolderGroup> groupTracksByFolder(const std::string& root, const std::vector<LibraryTrack>& tracks) {
    const std::size_t rootLen = trimmedLength(root);
    const bool rootEndsWithSeparator = rootLen > 0 && isSeparator(root[rootLen - 1]);

    FolderGroup loose;
    loose.name = folderLeafName(root);
    loose.path = root.substr(0, rootLen);
    loose.recursive = false;

    std::map<std::string, FolderGroup> subfolders;  // keyed by lower-cased name: "Rock" and "rock" are one folder
    for (const LibraryTrack& t : tracks) {
        if (!isUnderFolder(t.path, root) || t.path.size() <= rootLen) {
            continue;
        }
        std::size_t begin = rootLen + (rootEndsWithSeparator ? 0 : 1);
        const std::size_t slash = t.path.find_first_of("/\\", begin);
        if (slash == std::string::npos) {
            if (loose.trackCount == 0) {
                loose.firstTrackPath = t.path;
            }
            ++loose.trackCount;
            continue;
        }
        const std::string name = t.path.substr(begin, slash - begin);
        FolderGroup& g = subfolders[lowerCopy(name)];
        if (g.trackCount == 0) {
            g.name = name;
            g.path = t.path.substr(0, slash);
            g.firstTrackPath = t.path;
        }
        ++g.trackCount;
    }

    std::vector<FolderGroup> out;
    if (loose.trackCount > 0) {
        out.push_back(loose);
    }
    for (auto& entry : subfolders) {  // already sorted by lower-cased name
        out.push_back(std::move(entry.second));
    }
    return out;
}

std::vector<LibraryTrack> pickSuggestions(const std::vector<LibraryTrack>& all, std::size_t count, std::uint64_t seed) {
    if (count == 0 || all.empty()) {
        return {};
    }
    std::unordered_map<std::string, long long> artistScore;
    for (const LibraryTrack& t : all) {
        artistScore[lowerCopy(t.artist)] += t.playCount + (t.liked ? 1 : 0);
    }

    std::vector<const LibraryTrack*> candidates;
    for (const LibraryTrack& t : all) {
        if (t.playCount == 0) {
            candidates.push_back(&t);
        }
    }
    if (candidates.empty()) {  // everything has been played: suggest from the whole library
        for (const LibraryTrack& t : all) {
            candidates.push_back(&t);
        }
    }

    const auto order = [&](const LibraryTrack* t) { return mix(seed ^ hashPath(t->path)); };
    std::stable_sort(candidates.begin(), candidates.end(), [&](const LibraryTrack* a, const LibraryTrack* b) {
        const long long sa = artistScore[lowerCopy(a->artist)];
        const long long sb = artistScore[lowerCopy(b->artist)];
        if (sa != sb) {
            return sa > sb;
        }
        return order(a) < order(b);
    });

    std::vector<LibraryTrack> picked;
    std::unordered_map<std::string, int> perArtist;
    std::vector<const LibraryTrack*> skipped;
    for (const LibraryTrack* t : candidates) {
        if (picked.size() >= count) {
            break;
        }
        int& n = perArtist[lowerCopy(t->artist)];
        if (n >= 2) {
            skipped.push_back(t);
            continue;
        }
        ++n;
        picked.push_back(*t);
    }
    for (const LibraryTrack* t : skipped) {  // a small library: relax the two-per-artist cap
        if (picked.size() >= count) {
            break;
        }
        picked.push_back(*t);
    }
    return picked;
}

} // namespace lyric::core
