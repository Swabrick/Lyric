#include "Lyric/series/SeriesCatalogue.hpp"
#include "Lyric/core/PathUtil.hpp"

#include "Lyric/series/FilenameParser.hpp"

#include <algorithm>
#include <cctype>
#include <system_error>

namespace lyric::series {

namespace {

bool isVideoFile(const std::filesystem::path& path) {
    static const std::vector<std::string> kExtensions = {
        ".mkv", ".mp4", ".m4v", ".avi", ".mov", ".webm", ".wmv", ".flv", ".ts", ".mpg", ".mpeg"};

    std::string extension = lyric::core::pathToUtf8(path.extension());
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return std::find(kExtensions.begin(), kExtensions.end(), extension) != kExtensions.end();
}

} // namespace

SeriesCatalogue::SeriesCatalogue() = default;

SeriesCatalogue::SeriesCatalogue(Options options) : options_(options) {}

bool SeriesCatalogue::addFile(const std::string& path) {
    const std::filesystem::path fsPath = lyric::core::pathFromUtf8(path);

    const auto parsed = parseFilename(path);
    if (!parsed) {
        unparsedFiles_.push_back(path);
        return false;
    }

    // Folder layout, used as a fallback for whatever the filename lacks:
    //   <Show>/<Season N>/file.mkv   or   <Show>/file.mkv
    const std::filesystem::path parent = fsPath.parent_path();
    const std::string parentName = lyric::core::pathToUtf8(parent.filename());
    const std::optional<int> folderSeason = parseSeasonFolder(parentName);

    // --- Season ---
    int seasonNumber = 1;
    bool inferred = false;
    if (parsed->season) {
        seasonNumber = *parsed->season;
    } else if (folderSeason) {
        seasonNumber = *folderSeason;
    } else {
        inferred = true;
    }

    // --- Show name ---
    std::string showName = parsed->showName;
    if (showName.empty()) {
        const std::string folderName =
            folderSeason ? lyric::core::pathToUtf8(parent.parent_path().filename()) : parentName;
        showName = folderName;
    }
    if (showName.empty()) {
        showName = "Unknown Show";
    }

    // --- File it ---
    Show& show = shows_[normaliseShowKey(showName)];
    if (show.name.empty()) {
        show.name = showName;
    }

    Season& season = show.seasons[seasonNumber];
    if (season.episodes.empty()) {
        season.number = seasonNumber;
        season.numberInferred = inferred;
    } else if (!inferred) {
        // At least one file stated the season explicitly.
        season.numberInferred = false;
    }

    Episode episode;
    episode.number = parsed->episode;
    episode.endNumber = parsed->episodeEnd;
    episode.path = path;
    episode.absoluteNumbering = parsed->absoluteNumbering;

    const auto position = std::upper_bound(
        season.episodes.begin(), season.episodes.end(), episode,
        [](const Episode& a, const Episode& b) {
            return a.number != b.number ? a.number < b.number : a.path < b.path;
        });
    season.episodes.insert(position, std::move(episode));

    recomputeGaps(season);
    return true;
}

std::size_t SeriesCatalogue::scanDirectory(const std::filesystem::path& root) {
    std::vector<std::string> files;

    std::error_code error;
    std::filesystem::recursive_directory_iterator it(
        root, std::filesystem::directory_options::skip_permission_denied, error);
    if (error) {
        return 0;
    }

    for (const std::filesystem::recursive_directory_iterator end; it != end; it.increment(error)) {
        if (error) {
            break;
        }
        if (it->is_regular_file(error) && isVideoFile(it->path())) {
            files.push_back(lyric::core::pathToUtf8(it->path()));
        }
    }

    std::sort(files.begin(), files.end());

    std::size_t added = 0;
    for (const std::string& file : files) {
        if (addFile(file)) {
            ++added;
        }
    }
    return added;
}

void SeriesCatalogue::recomputeGaps(Season& season) const {
    season.missingEpisodes.clear();
    season.duplicateEpisodes.clear();

    // How many files cover each episode number (a multi-episode file
    // covers every number in its range).
    std::map<int, int> coverage;
    bool anyAbsolute = false;
    for (const Episode& episode : season.episodes) {
        const int last = episode.endNumber.value_or(episode.number);
        for (int n = episode.number; n <= last; ++n) {
            ++coverage[n];
        }
        anyAbsolute = anyAbsolute || episode.absoluteNumbering;
    }
    if (coverage.empty()) {
        return;
    }

    const int lowest = coverage.begin()->first;
    const int highest = coverage.rbegin()->first;

    // Absolute numbering often continues across seasons (season 2 starting
    // at 13), and specials start wherever they like - so only trust "must
    // start at 1" for normally numbered, non-special seasons.
    const bool expectStartAtOne =
        options_.flagMissingLeadingEpisodes && !anyAbsolute && season.number != 0;
    const int start = expectStartAtOne ? std::min(1, lowest) : lowest;

    for (int n = start; n <= highest; ++n) {
        if (coverage.find(n) == coverage.end()) {
            season.missingEpisodes.push_back(n);
        }
    }
    for (const auto& [number, count] : coverage) {
        if (count > 1) {
            season.duplicateEpisodes.push_back(number);
        }
    }
}

std::string formatNumberRanges(const std::vector<int>& numbers) {
    std::string text;
    std::size_t i = 0;
    while (i < numbers.size()) {
        std::size_t j = i;
        while (j + 1 < numbers.size() && numbers[j + 1] == numbers[j] + 1) {
            ++j;
        }
        if (!text.empty()) {
            text += ", ";
        }
        text += std::to_string(numbers[i]);
        if (j > i) {
            text += "-" + std::to_string(numbers[j]);
        }
        i = j + 1;
    }
    return text;
}

} // namespace lyric::series
