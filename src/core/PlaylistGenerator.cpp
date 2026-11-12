#include "Lyric/core/PlaylistGenerator.hpp"

#include "Lyric/core/MoodClassifier.hpp"
#include "Lyric/core/SimilarityRanker.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

namespace lyric::core {

namespace {

std::vector<std::string> wordsOf(std::string_view text) {
    std::vector<std::string> out;
    std::string folded = normalizeText(text);
    std::istringstream in(folded);
    std::string w;
    while (in >> w) out.push_back(w);
    return out;
}

bool has(const std::vector<std::string>& w, const char* word) { return std::find(w.begin(), w.end(), word) != w.end(); }

} // namespace

PlaylistIntent parseIntent(std::string_view text) {
    PlaylistIntent intent;
    intent.text = std::string(text);
    const auto w = wordsOf(text);
    const std::string folded = normalizeText(text);

    // genres (the classifier knows many spellings)
    const std::string g = findGenreIn(std::string(text));
    if (!g.empty()) intent.genres.push_back(g);

    // moods and ranges
    if (has(w, "chill") || has(w, "relaxing") || has(w, "calm") || has(w, "mellow") || has(w, "smooth")) { intent.moods.push_back("Chill"); intent.energyMax = 0.55; }
    if (has(w, "upbeat") || has(w, "happy") || has(w, "feelgood") || has(w, "sunny")) intent.moods.push_back("Upbeat");
    if (has(w, "sad") || has(w, "melancholic") || has(w, "heartbreak") || has(w, "emotional")) { intent.moods.push_back("Melancholic"); intent.energyMax = 0.6; }
    if (has(w, "energetic") || has(w, "hype") || has(w, "intense") || has(w, "aggressive")) { intent.moods.push_back("Energetic"); intent.energyMin = 0.65; }

    // activities
    if (has(w, "workout") || has(w, "gym") || has(w, "running") || has(w, "run") || has(w, "training")) { intent.activity = "workout"; intent.energyMin = std::max(intent.energyMin.value_or(0.0), 0.6); intent.bpmMin = 100.0; }
    else if (has(w, "study") || has(w, "focus") || has(w, "work") || has(w, "reading") || has(w, "concentration")) { intent.activity = "focus"; intent.energyMax = std::min(intent.energyMax.value_or(1.0), 0.6); }
    else if (has(w, "party") || has(w, "dance") || has(w, "club")) { intent.activity = "party"; intent.energyMin = std::max(intent.energyMin.value_or(0.0), 0.6); }
    else if (has(w, "sleep") || has(w, "bedtime") || has(w, "sleeping")) { intent.activity = "sleep"; intent.energyMax = 0.35; }
    else if (folded.find("late night") != std::string::npos || has(w, "midnight") || has(w, "latenight")) { intent.activity = "late-night"; intent.energyMax = std::min(intent.energyMax.value_or(1.0), 0.6); }
    else if (folded.find("road trip") != std::string::npos || has(w, "drive") || has(w, "driving") || has(w, "roadtrip")) { intent.activity = "road-trip"; }

    // discovery
    if (has(w, "new") || has(w, "fresh") || has(w, "discover") || has(w, "undiscovered") || has(w, "unknown")) intent.discoveryRatio = 0.6;
    if (has(w, "familiar") || has(w, "favourites") || has(w, "favorites") || has(w, "favourite") || has(w, "favorite")) intent.discoveryRatio = 0.1;
    if (folded.find("mostly new") != std::string::npos) intent.discoveryRatio = 0.7;
    if (folded.find("only new") != std::string::npos) intent.discoveryRatio = 0.9;
    if (folded.find("no explicit") != std::string::npos || has(w, "clean") || folded.find("family friendly") != std::string::npos) intent.allowExplicit = false;

    // length: "25 songs", "20 tracks"
    for (std::size_t i = 0; i + 1 < w.size(); ++i) {
        if (!w[i].empty() && std::all_of(w[i].begin(), w[i].end(), [](unsigned char c) { return std::isdigit(c) != 0; }) &&
            (w[i + 1] == "songs" || w[i + 1] == "tracks" || w[i + 1] == "song" || w[i + 1] == "track")) {
            intent.length = std::clamp(std::atoi(w[i].c_str()), 5, 200);
        }
    }
    // an artist after "like" / "similar to"
    for (std::size_t i = 0; i < w.size(); ++i) {
        if ((w[i] == "like" || (w[i] == "to" && i > 0 && w[i - 1] == "similar")) && i + 1 < w.size()) {
            std::string artist;
            for (std::size_t j = i + 1; j < w.size() && j < i + 4; ++j) {
                if (w[j] == "songs" || w[j] == "with" || w[j] == "but" || w[j] == "and") break;
                artist += (artist.empty() ? "" : " ") + w[j];
            }
            if (!artist.empty()) intent.seedArtist = artist;
        }
    }
    return intent;
}

namespace {

// The ranges the listener asked for are limits, not wishes: a song clearly outside one (a calm track in a workout
// list, a 70 BPM one when 100+ was asked for, a 1990s one in a "2010 and later" list) is left out.
bool breaksRange(const PlaylistIntent& intent, const RecommendationCandidate& c) {
    const TrackFeatureSet& f = c.features;
    if (f.energy) {
        if (intent.energyMin && *f.energy < *intent.energyMin - 0.08) return true;
        if (intent.energyMax && *f.energy > *intent.energyMax + 0.08) return true;
    }
    if (f.bpm) {
        if (intent.bpmMin && *f.bpm < *intent.bpmMin - 12.0) return true;
        if (intent.bpmMax && *f.bpm > *intent.bpmMax + 12.0) return true;
    }
    if (f.releaseYear > 0) {
        if (intent.minYear > 0 && f.releaseYear < intent.minYear) return true;
        if (intent.maxYear > 0 && f.releaseYear > intent.maxYear) return true;
    }
    return false;
}

double fitOf(const PlaylistIntent& intent, const RecommendationCandidate& c, double* confidence) {
    double sum = 0.0, weight = 0.0;
    auto add = [&](double w, double s) { sum += w * s; weight += w; };
    const TrackFeatureSet& f = c.features;
    if (!intent.genres.empty()) {
        if (!f.genres.empty()) {
            bool match = false;
            for (const std::string& g : f.genres) if (std::find(intent.genres.begin(), intent.genres.end(), g) != intent.genres.end()) match = true;
            add(3.0, match ? 1.0 : 0.05);
        }
    }
    if (!intent.moods.empty() && !f.mood.empty()) {
        add(2.0, std::find(intent.moods.begin(), intent.moods.end(), f.mood) != intent.moods.end() ? 1.0 : 0.3);
    }
    if (f.energy) {
        if (intent.energyMin && *f.energy < *intent.energyMin) add(2.0, std::max(0.0, 1.0 - (*intent.energyMin - *f.energy) * 4.0));
        else if (intent.energyMax && *f.energy > *intent.energyMax) add(2.0, std::max(0.0, 1.0 - (*f.energy - *intent.energyMax) * 4.0));
        else if (intent.energyMin || intent.energyMax) add(2.0, 1.0);
    }
    if (f.bpm) {
        if (intent.bpmMin && *f.bpm < *intent.bpmMin) add(1.0, std::max(0.0, 1.0 - (*intent.bpmMin - *f.bpm) / 40.0));
        else if (intent.bpmMax && *f.bpm > *intent.bpmMax) add(1.0, std::max(0.0, 1.0 - (*f.bpm - *intent.bpmMax) / 40.0));
        else if (intent.bpmMin || intent.bpmMax) add(1.0, 1.0);
    }
    if (f.releaseYear > 0) {
        if (intent.minYear > 0 && f.releaseYear < intent.minYear) add(1.5, 0.0);
        else if (intent.maxYear > 0 && f.releaseYear > intent.maxYear) add(1.5, 0.0);
        else if (intent.minYear > 0 || intent.maxYear > 0) add(1.5, 1.0);
    }
    if (!intent.seedArtist.empty()) {
        const bool same = std::find(f.artists.begin(), f.artists.end(), intent.seedArtist) != f.artists.end();
        add(1.5, same ? 1.0 : 0.4);
    }
    if (confidence) *confidence = weight > 0.0 ? std::min(1.0, weight / 4.0) : 0.0;
    return weight > 0.0 ? sum / weight : 0.5;
}

// The energy a track at position t (0..1) of a playlist with this profile should have.
double targetEnergy(const std::string& profile, double t) {
    if (profile == "energy-ramp") return 0.4 + 0.5 * std::min(1.0, t / 0.7) - (t > 0.9 ? 0.2 : 0.0);   // warm up, build, a short cool-down
    if (profile == "late-night") return 0.45 - 0.25 * t;                                              // a soft glide downward
    if (profile == "steady") return 0.5;
    return -1.0;                                                                                       // no energy plan
}

} // namespace

PlaylistResult generatePlaylist(const PlaylistIntent& intentIn, const std::vector<RecommendationCandidate>& candidates,
                                const RecommendationContext& ctxIn) {
    PlaylistResult result;
    const PulseConfig& cfg = ctxIn.config;
    PlaylistIntent intent = intentIn;
    RecommendationContext ctx = ctxIn;
    ctx.allowExplicit = ctx.allowExplicit && intent.allowExplicit;
    ctx.recentIdentities.clear();      // a playlist is not a continuation of what just played
    const std::size_t want = static_cast<std::size_t>(std::max(1, intent.length));

    std::string profile = intent.sequencing;
    if (profile == "auto") {
        if (intent.activity == "workout" || intent.activity == "party") profile = "energy-ramp";
        else if (intent.activity == "late-night" || intent.activity == "sleep") profile = "late-night";
        else if (intent.activity == "focus" || intent.activity == "study") profile = "steady";
        else if (intent.discoveryRatio >= 0.5) profile = "exploration";
        else profile = "plain";
    }

    struct Scored2 { std::size_t index; double score; double fit; bool unfamiliar; };
    std::vector<Scored2> pool;
    std::size_t rejectedByFilter = 0, rejectedByIntent = 0;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const RecommendationCandidate& c = candidates[i];
        if (!passesHardFilters(c, ctx, nullptr)) { ++rejectedByFilter; continue; }
        if (breaksRange(intent, c)) { ++rejectedByIntent; continue; }
        double fitConfidence = 0.0;
        const double fit = fitOf(intent, c, &fitConfidence);
        // A song that clearly does not fit what was asked for never gets in, however much the listener likes the artist.
        if (fitConfidence >= 0.4 && fit < 0.35) { ++rejectedByIntent; continue; }
        const double tasteAff = 0.55 * ctx.longTerm.artistAffinity(c.artistKey()) + 0.45 * (c.features.genres.empty() ? 0.0 : ctx.longTerm.genreAffinity(c.features.genres.front()));
        const double taste = 0.5 + 0.5 * tasteAff;
        double fresh = 0.6;
        if (c.features.releaseYear > 0) fresh = 0.4 + 0.6 * std::max(0.0, 1.0 - (ctx.currentYear - c.features.releaseYear) / 25.0);
        const double provider = (c.origin == "search" || c.origin == "radio" || c.origin == "related") ? 0.5 + 0.4 * c.originRank : 0.5;
        const double score = 0.45 * fit + 0.25 * taste + 0.20 * provider + 0.10 * fresh;
        const bool unfamiliar = !ctx.longTerm.knowsArtist(c.artistKey());
        pool.push_back({i, score, fit, unfamiliar});
    }
    std::sort(pool.begin(), pool.end(), [](const Scored2& a, const Scored2& b) { return a.score != b.score ? a.score > b.score : a.index < b.index; });

    // Familiar and new shares.
    const std::size_t wantNew = static_cast<std::size_t>(std::lround(intent.discoveryRatio * static_cast<double>(want)));
    std::vector<double> relevance(candidates.size(), 0.0);
    for (const Scored2& s : pool) relevance[s.index] = s.score;
    std::vector<std::size_t> newPool, knownPool;
    for (const Scored2& s : pool) (s.unfamiliar ? newPool : knownPool).push_back(s.index);

    DiversityOptions o;
    o.lambda = 0.8;
    o.maxPerArtist = cfg.playlistMaxPerArtist;
    o.maxPerAlbum = 4;
    o.maxConsecutiveSameArtist = 1;
    std::vector<std::size_t> chosen;
    o.count = std::min(wantNew, newPool.size());
    for (std::size_t i : selectDiverse(candidates, relevance, newPool, o, cfg)) chosen.push_back(i);
    o.count = want - std::min(want, chosen.size());
    o.alreadySelected = chosen;
    for (std::size_t i : selectDiverse(candidates, relevance, knownPool, o, cfg)) chosen.push_back(i);
    // Short of familiar songs: take more new ones (they passed the same intent and hard filters), or the other way round.
    if (chosen.size() < want) {
        std::vector<std::size_t> rest;
        for (const Scored2& s : pool) if (std::find(chosen.begin(), chosen.end(), s.index) == chosen.end()) rest.push_back(s.index);
        o.count = want - chosen.size();
        o.alreadySelected = chosen;
        for (std::size_t i : selectDiverse(candidates, relevance, rest, o, cfg)) chosen.push_back(i);
    }
    if (chosen.size() > want) chosen.resize(want);

    // Order by the sequencing profile.
    std::set<std::size_t> isNew;
    for (const Scored2& s : pool) if (s.unfamiliar) isNew.insert(s.index);
    std::vector<std::size_t> ordered;
    if (profile == "energy-ramp" || profile == "late-night") {
        // An energy plan is a sort: low to high for a build-up, high to low for a wind-down. A song without a measured
        // energy takes the middle of what is known, so it neither starts nor ends the list by accident.
        std::vector<double> known;
        for (std::size_t i : chosen) if (candidates[i].features.energy) known.push_back(*candidates[i].features.energy);
        std::sort(known.begin(), known.end());
        const double middle = known.empty() ? 0.5 : known[known.size() / 2];
        auto energyOf = [&](std::size_t i) { return candidates[i].features.energy.value_or(middle); };
        ordered = chosen;
        const bool rising = profile == "energy-ramp";
        std::stable_sort(ordered.begin(), ordered.end(), [&](std::size_t a, std::size_t b) {
            const double ea = energyOf(a), eb = energyOf(b);
            if (std::abs(ea - eb) > 1e-9) return rising ? ea < eb : ea > eb;
            return relevance[a] > relevance[b];
        });
        // Two songs by one artist in a row: swap the second with the next one that is not by either neighbour.
        for (std::size_t k = 1; k < ordered.size(); ++k) {
            if (candidates[ordered[k]].artistKey() != candidates[ordered[k - 1]].artistKey()) continue;
            for (std::size_t j = k + 1; j < ordered.size() && j <= k + 4; ++j) {
                const std::string& artist = candidates[ordered[j]].artistKey();
                if (artist != candidates[ordered[k - 1]].artistKey() && (k + 1 >= ordered.size() || j == k + 1 || artist != candidates[ordered[k + 1]].artistKey())) {
                    std::swap(ordered[k], ordered[j]);
                    break;
                }
            }
        }
    } else {
        std::vector<std::size_t> remaining = chosen;
        const std::size_t n = chosen.size();
        int sinceAnchor = 0;
        while (!remaining.empty()) {
            const double t = n <= 1 ? 0.0 : static_cast<double>(ordered.size()) / static_cast<double>(n - 1);
            const double target = targetEnergy(profile, t);
            const bool anchorSlot = profile == "exploration" && (ordered.empty() || sinceAnchor >= 2);
            std::size_t bestPos = 0;
            double bestCost = 1e9;
            for (std::size_t pos = 0; pos < remaining.size(); ++pos) {
                const std::size_t i = remaining[pos];
                const RecommendationCandidate& c = candidates[i];
                double cost = 0.0;
                if (target >= 0.0) cost += c.features.energy ? std::abs(*c.features.energy - target) * 1.5 : 0.25;
                if (!ordered.empty()) {
                    const RecommendationCandidate& prev = candidates[ordered.back()];
                    if (!c.artistKey().empty() && c.artistKey() == prev.artistKey()) cost += 1.0;
                    if (c.features.bpm && prev.features.bpm) cost += std::min(0.5, std::abs(*c.features.bpm - *prev.features.bpm) / 120.0);
                    cost += (1.0 - candidateSimilarity(c, prev, cfg)) * 0.25;
                }
                if (anchorSlot && isNew.count(i)) cost += 0.8;          // familiar songs anchor an exploration
                if (profile == "exploration" && !anchorSlot && !isNew.count(i)) cost += 0.2;
                cost -= relevance[i] * 0.2;                             // a better song wins a tie
                if (cost < bestCost) { bestCost = cost; bestPos = pos; }
            }
            const std::size_t picked = remaining[bestPos];
            remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(bestPos));
            ordered.push_back(picked);
            sinceAnchor = isNew.count(picked) ? sinceAnchor + 1 : 0;
        }
    }

    for (std::size_t i : ordered) {
        PlaylistTrack t;
        t.candidate = i;
        t.score = relevance[i];
        t.discovery = isNew.count(i) != 0;
        if (t.discovery) t.reasons.push_back("new_artist");
        double conf = 0.0;
        if (fitOf(intent, candidates[i], &conf) >= 0.7 && conf >= 0.4) t.reasons.push_back("fits_the_request");
        result.tracks.push_back(std::move(t));
    }
    if (result.tracks.size() < want) {
        result.complete = false;
        result.notes.push_back("Only " + std::to_string(result.tracks.size()) + " of " + std::to_string(want) + " songs were good enough; the rest were left out instead of padding the list.");
    }
    if (rejectedByFilter > 0) result.notes.push_back(std::to_string(rejectedByFilter) + " candidates were left out (already queued, unplayable, explicit or from a disliked artist).");
    if (rejectedByIntent > 0) result.notes.push_back(std::to_string(rejectedByIntent) + " candidates did not fit what was asked for.");
    return result;
}

} // namespace lyric::core
