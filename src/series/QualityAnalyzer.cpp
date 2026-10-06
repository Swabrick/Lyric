#include "Lyric/series/QualityAnalyzer.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <map>
#include <optional>
#include <sstream>

namespace lyric::series {

namespace {

// Most frequent key. Ties go to the LARGEST key so the answer never
// depends on input order.
template <typename Key>
Key mostCommon(const std::vector<Key>& keys) {
    std::map<Key, std::size_t> counts;
    for (const Key& key : keys) {
        ++counts[key];
    }
    const Key* best = nullptr;
    std::size_t bestCount = 0;
    for (const auto& [key, count] : counts) {
        if (count >= bestCount) {
            best = &key;
            bestCount = count;
        }
    }
    return *best;  // keys is never empty - callers check minEpisodes >= 1
}

// Judges one attribute across the season.
//   key(media)             -> the value to compare (width, rounded fps, ...)
//   agrees(a, b)           -> do two keys count as "the same"?
//   describe(media)        -> text for the report
template <typename KeyFn, typename AgreeFn, typename DescribeFn>
void checkAttribute(AnomalyKind kind, const std::vector<const EpisodeMedia*>& items,
                    std::size_t minEpisodes, KeyFn key, AgreeFn agrees, DescribeFn describe,
                    std::vector<Anomaly>& out) {
    if (items.empty() || items.size() < minEpisodes) {
        return;
    }

    using Key = decltype(key(*items.front()));
    std::vector<Key> keys;
    keys.reserve(items.size());
    for (const EpisodeMedia* item : items) {
        keys.push_back(key(*item));
    }

    const Key common = mostCommon(keys);

    std::size_t agreeing = 0;
    for (const Key& k : keys) {
        if (agrees(k, common)) {
            ++agreeing;
        }
    }
    if (agreeing * 2 <= items.size()) {
        return;  // no strict majority -> no trustworthy baseline
    }

    // Describe the baseline using the first episode that matches it.
    std::string expected;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (agrees(keys[i], common)) {
            expected = describe(*items[i]);
            break;
        }
    }

    for (std::size_t i = 0; i < items.size(); ++i) {
        if (!agrees(keys[i], common)) {
            out.push_back({kind, items[i]->episodeNumber, items[i]->path, expected,
                           describe(*items[i])});
        }
    }
}

std::string formatFrameRate(double fps) {
    std::ostringstream text;
    text << std::setprecision(5) << fps << " fps";
    return text.str();
}

} // namespace

std::vector<Anomaly> findQualityAnomalies(const std::vector<EpisodeMedia>& episodes,
                                          const QualityOptions& options) {
    std::vector<const EpisodeMedia*> withVideo;
    std::vector<const EpisodeMedia*> withAudio;
    for (const EpisodeMedia& episode : episodes) {
        if (episode.info.hasVideo) {
            withVideo.push_back(&episode);
        }
        if (episode.info.hasAudio) {
            withAudio.push_back(&episode);
        }
    }

    std::vector<Anomaly> anomalies;

    checkAttribute(
        AnomalyKind::Resolution, withVideo, options.minEpisodes,
        [](const EpisodeMedia& m) { return m.info.width; },
        [&options](int a, int b) {
            return std::abs(a - b) <= options.widthTolerance * static_cast<double>(b);
        },
        [](const EpisodeMedia& m) {
            return std::to_string(m.info.width) + "x" + std::to_string(m.info.height);
        },
        anomalies);

    checkAttribute(
        AnomalyKind::FrameRate, withVideo, options.minEpisodes,
        [](const EpisodeMedia& m) { return static_cast<int>(std::lround(m.info.frameRate)); },
        [](int a, int b) { return a == b; },
        [](const EpisodeMedia& m) { return formatFrameRate(m.info.frameRate); },
        anomalies);

    checkAttribute(
        AnomalyKind::AudioCodec, withAudio, options.minEpisodes,
        [](const EpisodeMedia& m) { return m.info.audioCodec; },
        [](const std::string& a, const std::string& b) { return a == b; },
        [](const EpisodeMedia& m) { return m.info.audioCodec; },
        anomalies);

    checkAttribute(
        AnomalyKind::AudioChannels, withAudio, options.minEpisodes,
        [](const EpisodeMedia& m) { return m.info.audioChannels; },
        [](int a, int b) { return a == b; },
        [](const EpisodeMedia& m) { return std::to_string(m.info.audioChannels) + " channels"; },
        anomalies);

    std::sort(anomalies.begin(), anomalies.end(), [](const Anomaly& a, const Anomaly& b) {
        if (a.episodeNumber != b.episodeNumber) {
            return a.episodeNumber < b.episodeNumber;
        }
        if (a.kind != b.kind) {
            return a.kind < b.kind;
        }
        return a.path < b.path;
    });
    return anomalies;
}

std::string anomalyKindName(AnomalyKind kind) {
    switch (kind) {
        case AnomalyKind::Resolution:    return "resolution";
        case AnomalyKind::FrameRate:     return "frame rate";
        case AnomalyKind::AudioCodec:    return "audio codec";
        case AnomalyKind::AudioChannels: return "audio channels";
    }
    return "unknown";
}

std::string describeAnomaly(const Anomaly& anomaly) {
    std::string episode = std::to_string(anomaly.episodeNumber);
    if (episode.size() < 2) {
        episode.insert(0, "0");
    }
    return "E" + episode + " " + anomalyKindName(anomaly.kind) + ": expected " +
           anomaly.expected + ", found " + anomaly.actual;
}

} // namespace lyric::series
