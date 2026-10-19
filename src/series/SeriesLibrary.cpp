#include "Lyric/series/SeriesLibrary.hpp"

#include "Lyric/core/PathUtil.hpp"
#include "Lyric/series/SeriesCatalogue.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <sstream>
#include <system_error>

namespace lyric::series {

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string fileNameOf(const std::string& utf8Path) {
    const auto slash = utf8Path.find_last_of("/\\");
    return slash == std::string::npos ? utf8Path : utf8Path.substr(slash + 1);
}

} // namespace

bool isSeriesVideoFile(const std::filesystem::path& path) {
    static const std::set<std::string> kExtensions{".mkv", ".mp4", ".m4v", ".avi", ".mov", ".webm", ".wmv", ".flv", ".ts", ".mpg", ".mpeg"};
    return kExtensions.count(lower(lyric::core::pathToUtf8(path.extension()))) > 0;
}

SeriesLibrary::SeriesLibrary(ProbeFunction probe) : probe_(std::move(probe)) {}

SeriesSnapshot SeriesLibrary::scan(const std::vector<std::filesystem::path>& folders, const std::atomic<bool>* cancel,
                                   const ProgressFunction& progress) const {
    std::vector<std::string> files;
    std::set<std::string> seen;
    for (const auto& root : folders) {
        std::error_code error;
        std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, error);
        if (error) {
            continue;
        }
        for (const std::filesystem::recursive_directory_iterator end; it != end; it.increment(error)) {
            if (error) {
                break;
            }
            if (cancel && cancel->load()) {
                return build(files, cancel, progress);
            }
            if (it->is_regular_file(error) && isSeriesVideoFile(it->path())) {
                std::error_code canonicalError;
                const auto canonical = std::filesystem::weakly_canonical(it->path(), canonicalError);
                const std::string key = lyric::core::pathToUtf8(canonicalError ? it->path() : canonical);
                if (seen.insert(key).second) {
                    files.push_back(lyric::core::pathToUtf8(it->path()));
                }
            }
        }
    }
    std::sort(files.begin(), files.end());
    return build(files, cancel, progress);
}

SeriesSnapshot SeriesLibrary::build(const std::vector<std::string>& utf8Files, const std::atomic<bool>* cancel,
                                    const ProgressFunction& progress) const {
    SeriesSnapshot snapshot;
    snapshot.fileCount = utf8Files.size();

    SeriesCatalogue catalogue;
    for (const std::string& file : utf8Files) {
        catalogue.addFile(file);
    }
    snapshot.unparsed = catalogue.unparsedFiles();

    // Probe every parsed file (this is the slow part: it opens each container).
    std::size_t total = 0;
    for (const auto& [key, show] : catalogue.shows()) {
        for (const auto& [number, season] : show.seasons) {
            total += season.episodes.size();
        }
    }
    std::size_t done = 0;

    for (const auto& [key, show] : catalogue.shows()) {
        ShowEntry entry;
        entry.name = show.name;
        for (const auto& [seasonNumber, season] : show.seasons) {
            SeasonEntry seasonEntry;
            seasonEntry.number = seasonNumber;
            seasonEntry.numberInferred = season.numberInferred;
            seasonEntry.missingEpisodes = season.missingEpisodes;
            seasonEntry.duplicateEpisodes = season.duplicateEpisodes;
            seasonEntry.missingText = formatNumberRanges(season.missingEpisodes);

            std::vector<EpisodeMedia> media;
            for (const Episode& episode : season.episodes) {
                EpisodeEntry e;
                e.number = episode.number;
                e.endNumber = episode.endNumber;
                e.path = episode.path;
                e.fileName = fileNameOf(episode.path);
                if (!(cancel && cancel->load())) {
                    e.info = probe_ ? probe_(episode.path) : std::nullopt;
                    ++done;
                    if (progress) {
                        progress(done, total);
                    }
                }
                if (e.info) {
                    media.push_back({episode.number, episode.path, *e.info});
                }
                seasonEntry.episodes.push_back(std::move(e));
            }
            std::stable_sort(seasonEntry.episodes.begin(), seasonEntry.episodes.end(),
                             [](const EpisodeEntry& a, const EpisodeEntry& b) { return a.number < b.number; });

            for (const Anomaly& a : findQualityAnomalies(media)) {
                for (EpisodeEntry& e : seasonEntry.episodes) {
                    if (e.path == a.path) {
                        e.anomalies.push_back(a);
                    }
                }
            }
            // Counted per episode (one episode that differs in three ways is still one episode to look at).
            for (const EpisodeEntry& e : seasonEntry.episodes) {
                if (!e.anomalies.empty()) {
                    ++seasonEntry.anomalyCount;
                }
            }
            entry.episodeCount += static_cast<int>(seasonEntry.episodes.size());
            entry.missingCount += static_cast<int>(seasonEntry.missingEpisodes.size());
            entry.anomalyCount += seasonEntry.anomalyCount;
            entry.seasons.push_back(std::move(seasonEntry));
        }
        snapshot.shows.push_back(std::move(entry));
    }
    std::sort(snapshot.shows.begin(), snapshot.shows.end(),
              [](const ShowEntry& a, const ShowEntry& b) { return lower(a.name) < lower(b.name); });
    return snapshot;
}

std::string nextEpisodePath(const SeriesSnapshot& snapshot, const std::string& currentPath) {
    for (const ShowEntry& show : snapshot.shows) {
        for (std::size_t s = 0; s < show.seasons.size(); ++s) {
            const auto& episodes = show.seasons[s].episodes;
            for (std::size_t i = 0; i < episodes.size(); ++i) {
                if (episodes[i].path != currentPath) {
                    continue;
                }
                if (i + 1 < episodes.size()) {
                    return episodes[i + 1].path;
                }
                for (std::size_t n = s + 1; n < show.seasons.size(); ++n) {
                    if (!show.seasons[n].episodes.empty()) {
                        return show.seasons[n].episodes.front().path;
                    }
                }
                return {};
            }
        }
    }
    return {};
}

std::string firstEpisodePath(const SeriesSnapshot& snapshot, const std::string& showName) {
    for (const ShowEntry& show : snapshot.shows) {
        if (show.name != showName) {
            continue;
        }
        for (const SeasonEntry& season : show.seasons) {
            if (!season.episodes.empty()) {
                return season.episodes.front().path;
            }
        }
    }
    return {};
}

std::vector<std::string> qualityBadges(const MediaInfo& info) {
    std::vector<std::string> badges;
    if (info.height > 0) {
        badges.push_back(info.height >= 2000 ? "4K" : std::to_string(info.height) + "p");
    }
    if (info.frameRate > 0.0) {
        std::ostringstream fps;
        const double rounded = std::round(info.frameRate * 100.0) / 100.0;
        if (std::abs(rounded - std::round(rounded)) < 0.005) {
            fps << static_cast<int>(std::round(rounded));
        } else {
            fps << rounded;
        }
        badges.push_back(fps.str() + " fps");
    }
    if (info.audioChannels > 0) {
        badges.push_back(info.audioChannels == 1 ? "mono" : info.audioChannels == 2 ? "stereo"
                         : info.audioChannels == 6 ? "5.1" : info.audioChannels == 8 ? "7.1"
                         : std::to_string(info.audioChannels) + " ch");
    }
    return badges;
}

} // namespace lyric::series
