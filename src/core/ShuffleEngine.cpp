#include "Lyric/core/ShuffleEngine.hpp"
#include "Lyric/core/PathUtil.hpp"
#include "Lyric/core/TrackIdentity.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <iostream>
#include <unordered_set>

namespace lyric::core {

namespace {

const std::unordered_set<std::string> kAudioExtensions = {
    ".mp3", ".flac", ".wav", ".ogg", ".m4a", ".wma", ".aac",
};

std::string toLower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                    [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

} // namespace

ShuffleEngine::ShuffleEngine() : rng_(std::random_device{}()) {}

bool ShuffleEngine::open(const std::string& dbPath) {
    return db_.open(dbPath);
}

int ShuffleEngine::scanFolder(const std::string& folderPath) {
    auto unplayed = db_.loadUnplayedDeck();
    auto played = db_.loadPlayedDeck();

    std::unordered_set<std::int64_t> known(unplayed.begin(), unplayed.end());
    known.insert(played.begin(), played.end());

    std::vector<std::int64_t> newTrackIds;

    try {
        for (const auto& entry : std::filesystem::recursive_directory_iterator(
                 folderPath, std::filesystem::directory_options::skip_permission_denied)) {
            if (!entry.is_regular_file()) {
                continue;
            }
            if (!kAudioExtensions.count(toLower(pathToUtf8(entry.path().extension())))) {
                continue;
            }

            const std::string entryPath = pathToUtf8(entry.path());
            auto identity = computeTrackIdentity(entryPath);
            if (!identity) {
                continue;
            }

            auto id = db_.upsertTrack(entryPath, identity->contentHash,
                                       identity->fileId, identity->fileSize);
            if (id < 0) {
                continue;
            }

            if (!known.count(id)) {
                newTrackIds.push_back(id);
                known.insert(id);
            }
        }
    } catch (const std::filesystem::filesystem_error& e) {
        std::cerr << "ShuffleEngine: error scanning '" << folderPath << "': " << e.what() << "\n";
    }

    if (!newTrackIds.empty()) {
        if (unplayed.empty() && played.empty()) {
            // First-ever scan: no deck exists yet - build a freshly
            // shuffled deck from everything just found.
            std::shuffle(newTrackIds.begin(), newTrackIds.end(), rng_);
            db_.saveUnplayedDeck(newTrackIds);
        } else {
            // Insert each new track into a RANDOM position within the
            // unplayed deck only - the played deck (history) is never
            // touched by a rescan.
            for (auto trackId : newTrackIds) {
                std::uniform_int_distribution<std::size_t> dist(0, unplayed.size());
                const std::size_t insertPos = dist(rng_);
                unplayed.insert(unplayed.begin() + static_cast<std::ptrdiff_t>(insertPos), trackId);
            }
            db_.saveUnplayedDeck(unplayed);
        }
    }

    return static_cast<int>(newTrackIds.size());
}

std::optional<std::string> ShuffleEngine::next() {
    auto unplayed = db_.loadUnplayedDeck();
    auto played = db_.loadPlayedDeck();

    if (unplayed.empty()) {
        if (played.empty()) {
            return std::nullopt; // catalog is genuinely empty
        }
        // Full cycle complete - reshuffle the played deck back into a
        // fresh unplayed deck for the next cycle. This is what keeps the
        // non-repeat invariant correct across cycle boundaries: everything
        // plays once before anything plays twice.
        std::shuffle(played.begin(), played.end(), rng_);
        unplayed = std::move(played);
        played.clear();
    }

    const std::int64_t nextId = unplayed.front();
    unplayed.erase(unplayed.begin());
    played.push_back(nextId);

    db_.saveUnplayedDeck(unplayed);
    db_.savePlayedDeck(played);

    for (const auto& track : db_.allTracks()) {
        if (track.id == nextId) {
            return track.path;
        }
    }
    return std::nullopt;
}

void ShuffleEngine::resetHistory() {
    auto allTracks = db_.allTracks();
    std::vector<std::int64_t> ids;
    ids.reserve(allTracks.size());
    for (const auto& track : allTracks) {
        ids.push_back(track.id);
    }

    std::shuffle(ids.begin(), ids.end(), rng_);
    db_.saveUnplayedDeck(ids);
    db_.savePlayedDeck({});
}

std::size_t ShuffleEngine::unplayedCount() {
    return db_.loadUnplayedDeck().size();
}

std::size_t ShuffleEngine::playedCount() {
    return db_.loadPlayedDeck().size();
}

} // namespace lyric::core
