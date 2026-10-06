// Throwaway tool: scans a folder, prints the Show -> Season -> Episode
// catalogue, then reports sequence gaps, duplicates and quality anomalies.
//
//   lyric_series_smoketest <folder> [--no-probe]
//
// --no-probe skips reading container metadata (much faster; gaps only).

#include "Lyric/series/MediaProbe.hpp"
#include "Lyric/series/QualityAnalyzer.hpp"
#include "Lyric/series/SeriesCatalogue.hpp"

#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>

using namespace lyric::series;

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: lyric_series_smoketest <folder> [--no-probe]\n";
        return 1;
    }

    const std::filesystem::path root = argv[1];
    const bool probe = !(argc >= 3 && std::strcmp(argv[2], "--no-probe") == 0);

    if (!std::filesystem::is_directory(root)) {
        std::cerr << "Not a folder: " << root.string() << "\n";
        return 1;
    }

    SeriesCatalogue catalogue;
    const std::size_t count = catalogue.scanDirectory(root);
    std::cout << "Catalogued " << count << " episode file(s) in " << catalogue.shows().size()
              << " show(s).\n";

    std::size_t totalMissing = 0;
    std::size_t totalAnomalies = 0;

    for (const auto& [key, show] : catalogue.shows()) {
        std::cout << "\n" << show.name << "\n";

        for (const auto& [seasonNumber, season] : show.seasons) {
            std::cout << "  Season " << seasonNumber << "  (" << season.episodes.size()
                      << " file(s))";
            if (season.numberInferred) {
                std::cout << "  [season assumed - not stated in name or folder]";
            }
            std::cout << "\n";

            if (!season.missingEpisodes.empty()) {
                totalMissing += season.missingEpisodes.size();
                std::cout << "    MISSING episodes: " << formatNumberRanges(season.missingEpisodes)
                          << "\n";
            }
            if (!season.duplicateEpisodes.empty()) {
                std::cout << "    DUPLICATE episodes: "
                          << formatNumberRanges(season.duplicateEpisodes) << "\n";
            }

            if (!probe) {
                continue;
            }

            std::vector<EpisodeMedia> media;
            for (const Episode& episode : season.episodes) {
                if (auto info = probeMedia(episode.path)) {
                    media.push_back({episode.number, episode.path, *info});
                } else {
                    std::cout << "    (could not read media info: " << episode.path << ")\n";
                }
            }

            for (const Anomaly& anomaly : findQualityAnomalies(media)) {
                ++totalAnomalies;
                std::cout << "    QUALITY: " << describeAnomaly(anomaly) << "\n";
            }
        }
    }

    if (!catalogue.unparsedFiles().empty()) {
        std::cout << "\nVideo files with no recognisable episode number ("
                  << catalogue.unparsedFiles().size() << "):\n";
        for (const std::string& path : catalogue.unparsedFiles()) {
            std::cout << "  " << path << "\n";
        }
    }

    std::cout << "\nSummary: " << totalMissing << " missing episode(s)";
    if (probe) {
        std::cout << ", " << totalAnomalies << " quality anomaly(ies)";
    }
    std::cout << ".\n";
    return 0;
}
