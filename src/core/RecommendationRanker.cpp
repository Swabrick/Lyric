#include "Lyric/core/RecommendationRanker.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace lyric::core {

bool passesHardFilters(const RecommendationCandidate& c, const RecommendationContext& ctx, std::string* reason) {
    auto fail = [&](const char* why) { if (reason) *reason = why; return false; };
    if (!c.playable) return fail("unplayable");
    if (!c.identity.valid()) return fail("unidentified");
    if (ctx.excludedIds.count(c.identity.canonicalId)) return fail("already-queued");
    if (c.explicitContent && !ctx.allowExplicit) return fail("explicit");
    if (ctx.longTerm.dislikes(c.artistKey()) || ctx.session.dislikes(c.artistKey())) return fail("disliked-artist");
    for (const RecordingIdentity& recent : ctx.recentIdentities) {
        // The same song (any version) by the same artist as one just played would sound like a repeat.
        if (sameWorkAndArtist(c.identity, recent)) return fail("same-song-as-recent");
    }
    if (ctx.seedIdentity.valid() && sameWorkAndArtist(c.identity, ctx.seedIdentity)) return fail("same-song-as-recent");
    return true;
}

namespace {

double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

bool shares(const std::vector<std::string>& a, const std::vector<std::string>& b) {
    for (const std::string& x : a) if (std::find(b.begin(), b.end(), x) != b.end()) return true;
    return false;
}

double bestAffinity(const std::vector<std::string>& names, const TasteProfile& profile, bool genre) {
    double best = 0.0;
    bool any = false;
    for (const std::string& n : names) {
        const double a = genre ? profile.genreAffinity(n) : profile.artistAffinity(n);
        if (!any || std::abs(a) > std::abs(best)) { best = a; any = true; }
    }
    return best;
}

} // namespace

RecommendationScore scoreCandidate(const RecommendationCandidate& c, const RecommendationContext& ctx) {
    RecommendationScore out;
    std::string why;
    if (!passesHardFilters(c, ctx, &why)) {
        out.accepted = false;
        out.rejectedBecause = why;
        return out;
    }
    const PulseConfig& cfg = ctx.config;
    ScoreBreakdown& p = out.parts;
    const bool haveSeed = !ctx.seed.artists.empty() || !ctx.seed.genres.empty() || ctx.seed.bpm || ctx.seed.energy;
    const bool provided = (c.origin == "radio" || c.origin == "related") && c.originRank > 0.0;
    const double providerSimilarity = provided ? 0.5 + 0.4 * c.originRank : 0.0;

    // ---- 1. musical similarity to the seed ----
    SimilarityEvidence ev;
    if (haveSeed) ev = compareFeatures(ctx.seed, c.features, cfg);
    if (ev.confidence < 0.35 && provided) {
        // Little to compare: trust the source that said "this goes with that".
        p.musical = {providerSimilarity, 0.55};
        out.reasons.push_back("provider_related");
    } else if (provided) {
        p.musical = {0.7 * ev.score + 0.3 * providerSimilarity, std::max(ev.confidence, 0.5)};
        out.reasons.insert(out.reasons.end(), ev.reasons.begin(), ev.reasons.end());
    } else {
        p.musical = {ev.score, ev.confidence};
        out.reasons.insert(out.reasons.end(), ev.reasons.begin(), ev.reasons.end());
    }

    // ---- 2. taste (long-term and this session) ----
    {
        const double artistAff = 0.6 * bestAffinity(c.features.artists, ctx.longTerm, false) + 0.4 * bestAffinity(c.features.artists, ctx.session, false);
        const double genreAff = 0.6 * bestAffinity(c.features.genres, ctx.longTerm, true) + 0.4 * bestAffinity(c.features.genres, ctx.session, true);
        const bool artistKnown = ctx.longTerm.knowsArtist(c.artistKey()) || ctx.session.knowsArtist(c.artistKey());
        const bool genreKnown = genreAff != 0.0;
        double affinity = 0.0, evidence = 0.0;
        if (artistKnown) { affinity += 0.55 * artistAff; evidence += 0.55; }
        if (genreKnown) { affinity += 0.45 * genreAff; evidence += 0.45; }
        if (evidence > 0.0) affinity /= evidence;
        p.taste.value = clamp01(0.5 + 0.5 * affinity);
        // Nothing known about this artist or genre: neutral, and low confidence.
        p.taste.confidence = evidence > 0.0 ? clamp01(ctx.longTerm.profileConfidence * (0.5 + evidence * 0.5) + 0.1) : 0.15;
        if (p.taste.value >= 0.7 && p.taste.confidence >= 0.4) out.reasons.push_back("matches_your_taste");
    }

    // ---- 3. mood / energy continuity with what just played ----
    {
        const TrackFeatureSet& last = ctx.recentSession.empty() ? ctx.seed : ctx.recentSession.back();
        double sum = 0.0, weight = 0.0;
        if (last.energy && c.features.energy) {
            sum += 2.0 * (1.0 - std::min(1.0, std::abs(*last.energy - *c.features.energy) * 1.5));
            weight += 2.0;
        }
        if (!last.mood.empty() && !c.features.mood.empty()) {
            const SimilarityEvidence m = compareFeatures(
                [&] { TrackFeatureSet t; t.mood = last.mood; t.provenance["mood"] = "analysis"; return t; }(),
                [&] { TrackFeatureSet t; t.mood = c.features.mood; t.provenance["mood"] = "analysis"; return t; }(), cfg);
            sum += 1.5 * m.score;
            weight += 1.5;
            if (m.score >= 0.8) out.reasons.push_back("similar_mood");
        }
        if (last.bpm && c.features.bpm) {
            const double d = std::abs(*last.bpm - *c.features.bpm);
            sum += 1.0 * (1.0 - std::min(1.0, d / (cfg.bpmTolerance * 1.5)));
            weight += 1.0;
        }
        p.mood = weight > 0.0 ? ComponentScore{sum / weight, 0.8} : ComponentScore{0.5, 0.0};
    }

    // ---- 4. genre ----
    {
        if (!c.features.genres.empty() && !ctx.seed.genres.empty()) {
            const double s = shares(c.features.genres, ctx.seed.genres) ? 1.0 : 0.25;
            p.genre = {s, std::min(sourceTrust(c.features.provenance.count("genre") ? c.features.provenance.at("genre") : "inferred"), 0.85)};
            if (s >= 1.0) out.reasons.push_back("similar_genre");
        } else {
            p.genre = {0.5, 0.0};
        }
    }

    // ---- 5. artist relationship ----
    {
        const bool sameArtist = !ctx.seed.artists.empty() && shares(c.features.artists, ctx.seed.artists);
        const bool related = shares(c.features.artists, ctx.seed.relatedArtists) || shares(ctx.seed.artists, c.features.relatedArtists);
        if (sameArtist) { p.artist = {0.8, 0.9}; out.reasons.push_back("same_artist"); }
        else if (related) { p.artist = {0.85, 0.8}; out.reasons.push_back("related_artist"); }
        else if (provided) p.artist = {providerSimilarity, 0.6};
        else if (ctx.longTerm.artistAffinity(c.artistKey()) > 0.2) p.artist = {0.65, 0.6};
        else p.artist = {0.3, 0.4};
    }

    // ---- 6. discovery value: an artist the listener does not know, but that fits ----
    {
        const bool unfamiliar = !ctx.longTerm.knowsArtist(c.artistKey()) && !ctx.session.knowsArtist(c.artistKey());
        const double connection = std::max(p.musical.confidence >= 0.3 ? p.musical.value : 0.0, p.artist.confidence >= 0.5 && p.artist.value >= 0.5 ? p.artist.value : 0.0);
        if (unfamiliar && connection >= 0.5) {
            p.discovery = {clamp01(connection * (0.55 + 0.45 * ctx.longTerm.discoveryOpenness)), 0.6};
            out.reasons.push_back("new_artist_fits_taste");
        } else {
            p.discovery = {0.1, 0.6};
        }
    }

    // ---- 7. freshness: release year and how recently it was shown ----
    {
        double value = 0.6;
        if (c.features.releaseYear > 0) value = 0.4 + 0.6 * std::max(0.0, 1.0 - (ctx.currentYear - c.features.releaseYear) / 25.0);
        if (c.exposureCount > 0) value *= 1.0 - std::min(0.8, 0.3 * c.exposureCount);
        if (c.lastExposedAt > 0 && ctx.now - c.lastExposedAt < static_cast<std::int64_t>(cfg.exposureWindowHours) * 3600) value *= 0.4;
        p.freshness = {clamp01(value), 0.5};
        if (value >= 0.8) out.reasons.push_back("fresh");
    }

    struct Dim { const ComponentScore* part; double weight; };
    const Dim dims[] = {{&p.musical, cfg.wMusicalSimilarity}, {&p.taste, cfg.wTaste}, {&p.mood, cfg.wMoodContinuity},
                        {&p.genre, cfg.wGenre}, {&p.artist, cfg.wArtist}, {&p.discovery, cfg.wDiscovery}, {&p.freshness, cfg.wFreshness}};
    double weighted = 0.0, weights = 0.0, total = 0.0;
    for (const Dim& d : dims) {
        weighted += d.weight * d.part->confidence * d.part->value;
        weights += d.weight * d.part->confidence;
        total += d.weight;
    }
    out.score = weights > 0.0 ? clamp01(weighted / weights) : 0.0;
    out.confidence = total > 0.0 ? clamp01(weights / total) : 0.0;

    // closeness: how near the seed this is, from the three "nearness" dimensions that have evidence.
    {
        const ComponentScore* near[] = {&p.musical, &p.artist, &p.genre};
        const double nw[] = {0.45, 0.30, 0.25};
        double s = 0.0, w = 0.0;
        for (int i = 0; i < 3; ++i) {
            if (near[i]->confidence < 0.25) continue;
            s += nw[i] * near[i]->value;
            w += nw[i];
        }
        p.closeness = w > 0.0 ? s / w : 0.0;
    }
    std::sort(out.reasons.begin(), out.reasons.end());
    out.reasons.erase(std::unique(out.reasons.begin(), out.reasons.end()), out.reasons.end());
    return out;
}

double candidateSimilarity(const RecommendationCandidate& a, const RecommendationCandidate& b, const PulseConfig& config) {
    const SimilarityEvidence ev = compareFeatures(a.features, b.features, config);
    double s = ev.confidence >= 0.3 ? ev.score : 0.0;
    // Evidence-poor songs: fall back on the artist and the genre, which is what the ear notices first.
    if (ev.confidence < 0.3) {
        if (a.artistKey() == b.artistKey() && !a.artistKey().empty()) s = 0.9;
        else if (shares(a.features.genres, b.features.genres)) s = 0.5;
        else s = 0.2;
    } else if (a.artistKey() == b.artistKey() && !a.artistKey().empty()) {
        s = std::max(s, 0.85);
    }
    return s;
}

std::vector<std::size_t> selectDiverse(const std::vector<RecommendationCandidate>& candidates, const std::vector<double>& relevance,
                                       const std::vector<std::size_t>& pool, const DiversityOptions& o, const PulseConfig& config) {
    std::vector<std::size_t> chosen;
    std::vector<std::size_t> remaining = pool;
    std::map<std::string, int> perArtist, perAlbum;
    std::vector<std::string> sequence = o.precedingArtists;   // artists in play order, for the "in a row" rule
    std::vector<std::size_t> existing = o.alreadySelected;
    for (std::size_t i : existing) {
        ++perArtist[candidates[i].artistKey()];
        if (!candidates[i].albumKey().empty()) ++perAlbum[candidates[i].albumKey()];
    }

    while (chosen.size() < o.count && !remaining.empty()) {
        double bestValue = -1e9;
        std::size_t bestPos = remaining.size();
        for (std::size_t pos = 0; pos < remaining.size(); ++pos) {
            const std::size_t i = remaining[pos];
            const RecommendationCandidate& c = candidates[i];
            // Limits.
            if (!c.artistKey().empty() && perArtist[c.artistKey()] >= o.maxPerArtist) continue;
            if (!c.albumKey().empty() && perAlbum[c.albumKey()] >= o.maxPerAlbum) continue;
            bool run = false;
            if (!c.artistKey().empty() && static_cast<int>(sequence.size()) >= o.maxConsecutiveSameArtist) {
                run = true;
                for (int k = 1; k <= o.maxConsecutiveSameArtist; ++k) {
                    if (sequence[sequence.size() - static_cast<std::size_t>(k)] != c.artistKey()) { run = false; break; }
                }
            }
            if (run) continue;
            bool sameSong = false;
            for (std::size_t j : chosen) if (sameWorkAndArtist(c.identity, candidates[j].identity)) { sameSong = true; break; }
            for (std::size_t j : existing) if (sameWorkAndArtist(c.identity, candidates[j].identity)) { sameSong = true; break; }
            if (sameSong) continue;

            double maxSim = 0.0;
            for (std::size_t j : chosen) maxSim = std::max(maxSim, candidateSimilarity(c, candidates[j], config));
            for (std::size_t j : existing) maxSim = std::max(maxSim, candidateSimilarity(c, candidates[j], config));
            const double value = o.lambda * relevance[i] - (1.0 - o.lambda) * maxSim;
            if (value > bestValue) { bestValue = value; bestPos = pos; }
        }
        if (bestPos == remaining.size()) break;   // everything left breaks a limit
        const std::size_t picked = remaining[bestPos];
        remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(bestPos));
        chosen.push_back(picked);
        ++perArtist[candidates[picked].artistKey()];
        if (!candidates[picked].albumKey().empty()) ++perAlbum[candidates[picked].albumKey()];
        sequence.push_back(candidates[picked].artistKey());
    }
    return chosen;
}

} // namespace lyric::core
