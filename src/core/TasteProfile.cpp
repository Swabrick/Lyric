#include "Lyric/core/TasteProfile.hpp"

#include "Lyric/core/RecordingIdentity.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace lyric::core {

const char* eventTypeName(ListeningEventType type) {
    switch (type) {
    case ListeningEventType::Started: return "started";
    case ListeningEventType::Progress: return "progress";
    case ListeningEventType::Completed: return "completed";
    case ListeningEventType::Skipped: return "skipped";
    case ListeningEventType::Liked: return "liked";
    case ListeningEventType::Disliked: return "disliked";
    case ListeningEventType::Saved: return "saved";
    case ListeningEventType::RemovedFromLibrary: return "removed";
    case ListeningEventType::Replayed: return "replayed";
    case ListeningEventType::AddedToQueue: return "queued";
    }
    return "started";
}

std::optional<ListeningEventType> eventTypeFromName(const std::string& name) {
    for (ListeningEventType t : {ListeningEventType::Started, ListeningEventType::Progress, ListeningEventType::Completed,
                                 ListeningEventType::Skipped, ListeningEventType::Liked, ListeningEventType::Disliked,
                                 ListeningEventType::Saved, ListeningEventType::RemovedFromLibrary,
                                 ListeningEventType::Replayed, ListeningEventType::AddedToQueue}) {
        if (name == eventTypeName(t)) return t;
    }
    return std::nullopt;
}

double eventValue(const ListeningEvent& e) {
    switch (e.type) {
    case ListeningEventType::Started: return 0.1;
    case ListeningEventType::Progress: return e.listenedFraction >= 0.5 ? 0.5 : 0.2;
    case ListeningEventType::Completed: return 1.0;
    case ListeningEventType::Replayed: return 1.2;
    case ListeningEventType::Liked:
    case ListeningEventType::Saved: return 2.5;
    case ListeningEventType::AddedToQueue: return 0.7;
    case ListeningEventType::RemovedFromLibrary: return -1.0;
    case ListeningEventType::Disliked: return -3.0;
    case ListeningEventType::Skipped:
        // A skip says little without the context: how far the song got is the best clue.
        if (e.listenedFraction < 0.15) return -0.6;
        if (e.listenedFraction < 0.5) return -0.25;
        return -0.05;
    }
    return 0.0;
}

ListeningEvent eventFromPlay(const PlayRecord& r) {
    ListeningEvent e;
    e.canonicalTrackId = makeIdentity({r.title, r.artist, "", "", 0}).canonicalId;
    e.sourceId = r.id;
    e.timestamp = r.when;
    e.listenedFraction = std::clamp(r.fraction, 0.0, 1.0);
    e.type = r.fraction >= 0.85 ? ListeningEventType::Completed : ListeningEventType::Skipped;
    e.artist = parseTrack(r.title, r.artist).primaryArtist;
    e.genre = r.genre;
    e.energy = r.energy;
    e.bpm = r.bpm;
    e.context = "history";
    e.eventId = r.id + "@" + std::to_string(r.when);
    return e;
}

double TasteProfile::artistAffinity(const std::string& a) const {
    for (const Scored& s : artists) if (s.name == a) return s.score;
    return 0.0;
}
double TasteProfile::genreAffinity(const std::string& g) const {
    for (const Scored& s : genres) if (s.name == g) return s.score;
    return 0.0;
}
double TasteProfile::moodAffinity(const std::string& m) const {
    for (const Scored& s : moods) if (s.name == m) return s.score;
    return 0.0;
}
bool TasteProfile::dislikes(const std::string& a) const {
    for (const Scored& s : dislikedArtists) if (s.name == a) return true;
    return false;
}

namespace {

struct Tally {
    double sum = 0.0;
    int negative = 0;
    bool explicitDislike = false;
};

std::vector<Scored> sortedAffinities(const std::map<std::string, Tally>& tallies) {
    std::vector<Scored> out;
    for (const auto& [name, t] : tallies) out.push_back({name, std::tanh(t.sum / 2.0)});
    std::sort(out.begin(), out.end(), [](const Scored& a, const Scored& b) { return a.score != b.score ? a.score > b.score : a.name < b.name; });
    return out;
}

} // namespace

TasteProfile buildTasteProfile(const std::vector<ListeningEvent>& events, std::int64_t now, double halfLifeSeconds) {
    TasteProfile profile;
    profile.updatedAt = now;
    std::map<std::string, Tally> artists, genres, moods;
    double weightedEnergy = 0.0, energyWeight = 0.0, weightedBpm = 0.0, bpmWeight = 0.0;
    double evidence = 0.0;
    double explorePositive = 0.0, exploreNegative = 0.0;

    for (const ListeningEvent& e : events) {
        const double age = static_cast<double>(std::max<std::int64_t>(0, now - e.timestamp));
        const double decay = halfLifeSeconds > 0.0 ? std::exp(-std::log(2.0) * age / halfLifeSeconds) : 1.0;
        const double value = eventValue(e) * decay;
        evidence += std::abs(value);

        if (!e.artist.empty()) {
            profile.heardArtists.insert(e.artist);
            Tally& t = artists[e.artist];
            t.sum += value;
            if (value < 0.0 && e.type != ListeningEventType::Disliked) ++t.negative;
            if (e.type == ListeningEventType::Disliked) t.explicitDislike = true;
        }
        if (!e.genre.empty()) {
            Tally& t = genres[e.genre];
            t.sum += value;
            if (value < 0.0 && e.type != ListeningEventType::Disliked) ++t.negative;
            if (e.type == ListeningEventType::Disliked) t.explicitDislike = true;
        }
        if (!e.mood.empty()) moods[e.mood].sum += value;

        // The shape of what is liked: only positive events count for it.
        if (value > 0.0) {
            if (e.energy >= 0.0) { weightedEnergy += e.energy * value; energyWeight += value; }
            if (e.bpm > 0.0) { weightedBpm += e.bpm * value; bpmWeight += value; }
        }
        // How well unfamiliar picks went (radio exploration / discovery shelves).
        if (e.context.find("explore") != std::string::npos || e.context.find("discover") != std::string::npos) {
            if (e.type == ListeningEventType::Completed || e.type == ListeningEventType::Liked || e.type == ListeningEventType::Saved ||
                e.type == ListeningEventType::Replayed) explorePositive += decay;
            else if (e.type == ListeningEventType::Disliked || (e.type == ListeningEventType::Skipped && e.listenedFraction < 0.3)) exploreNegative += decay;
        }
    }

    profile.artists = sortedAffinities(artists);
    profile.genres = sortedAffinities(genres);
    profile.moods = sortedAffinities(moods);
    for (const auto& [name, t] : artists) {
        const double affinity = std::tanh(t.sum / 2.0);
        // One skip is not a verdict: an artist is disliked on an explicit dislike or after repeated early skips.
        if (t.explicitDislike || (t.negative >= 3 && affinity <= -0.5)) profile.dislikedArtists.push_back({name, affinity});
    }
    for (const auto& [name, t] : genres) {
        const double affinity = std::tanh(t.sum / 2.0);
        if (t.explicitDislike || (t.negative >= 4 && affinity <= -0.6)) profile.dislikedFeatures.push_back({"genre:" + name, affinity});
    }
    if (energyWeight > 0.0) {
        profile.preferredEnergy = weightedEnergy / energyWeight;
        profile.featurePreferences.push_back({profile.preferredEnergy >= 0.6 ? "energy:high" : (profile.preferredEnergy <= 0.4 ? "energy:low" : "energy:medium"), 1.0});
    }
    if (bpmWeight > 0.0) {
        profile.preferredBpm = weightedBpm / bpmWeight;
        profile.featurePreferences.push_back({profile.preferredBpm >= 115 ? "tempo:fast" : (profile.preferredBpm <= 90 ? "tempo:slow" : "tempo:medium"), 1.0});
    }
    const double exploreEvents = explorePositive + exploreNegative;
    profile.discoveryOpenness = exploreEvents >= 2.5
        ? std::clamp(0.5 + 0.4 * std::tanh((explorePositive - exploreNegative) / 4.0), 0.1, 0.9)
        : 0.5;
    profile.profileConfidence = 1.0 - std::exp(-evidence / 10.0);
    return profile;
}

TasteProfile buildLongTermTaste(const std::vector<ListeningEvent>& events, std::int64_t now, const PulseConfig& config) {
    return buildTasteProfile(events, now, config.longTermHalfLifeDays * 86400.0);
}

TasteProfile buildSessionTaste(const std::vector<ListeningEvent>& events, const std::string& sessionId, std::int64_t now,
                               const PulseConfig& config) {
    std::vector<ListeningEvent> mine;
    for (const ListeningEvent& e : events) if (e.sessionId == sessionId) mine.push_back(e);
    return buildTasteProfile(mine, now, config.sessionHalfLifeMinutes * 60.0);
}

} // namespace lyric::core
