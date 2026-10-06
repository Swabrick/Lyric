#pragma once

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lyric::series {

/// One video file placed in the catalogue.
struct Episode {
    int number = 0;                  ///< First episode the file covers.
    std::optional<int> endNumber;    ///< Last episode, for multi-episode files.
    std::string path;                ///< Path exactly as it was given to addFile().
    bool absoluteNumbering = false;  ///< Named "- 05" style (no season in the name).
};

struct Season {
    int number = 0;

    /// True when neither the filename nor a "Season N" folder stated the
    /// season, so we assumed season 1.
    bool numberInferred = false;

    /// Sorted by episode number (then path, so ordering is deterministic).
    std::vector<Episode> episodes;

    /// Episode numbers that should exist but have no file, ascending.
    std::vector<int> missingEpisodes;

    /// Episode numbers covered by more than one file, ascending.
    std::vector<int> duplicateEpisodes;
};

struct Show {
    std::string name;                ///< Display name (first spelling seen).
    std::map<int, Season> seasons;   ///< Keyed and sorted by season number.
};

/// Module 4: organises video files into Show -> Season -> Episode and
/// flags sequence gaps and duplicates.
///
/// Pure logic - it never opens or decodes files, it only reads names (and
/// folder names), so it is fast and fully unit-testable with made-up paths.
class SeriesCatalogue {
public:
    struct Options {
        /// If true, a season whose lowest episode is not 1 reports the
        /// episodes before it as missing (files 03, 04, 05 -> missing 1, 2).
        /// Skipped for seasons with absolute numbering and for season 0
        /// (specials), where starting above 1 is normal.
        bool flagMissingLeadingEpisodes = true;
    };

    SeriesCatalogue();
    explicit SeriesCatalogue(Options options);

    /// Parses `path` and files it. Returns false (and remembers the path in
    /// unparsedFiles()) if no episode number could be found in the name.
    bool addFile(const std::string& path);

    /// Recursively adds every video file under `root` (sorted by path, so
    /// results don't depend on the filesystem's iteration order). Returns
    /// how many files were successfully catalogued.
    std::size_t scanDirectory(const std::filesystem::path& root);

    /// Shows keyed by normalised name (see normaliseShowKey), sorted.
    const std::map<std::string, Show>& shows() const { return shows_; }

    /// Video files whose names had no recognisable episode marker.
    const std::vector<std::string>& unparsedFiles() const { return unparsedFiles_; }

private:
    void recomputeGaps(Season& season) const;

    Options options_;
    std::map<std::string, Show> shows_;
    std::vector<std::string> unparsedFiles_;
};

/// Formats ascending numbers as compact ranges: {4} -> "4",
/// {1,2,3,7,9,10} -> "1-3, 7, 9-10". Empty input gives "".
std::string formatNumberRanges(const std::vector<int>& numbers);

} // namespace lyric::series
