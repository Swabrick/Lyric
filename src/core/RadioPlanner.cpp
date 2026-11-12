#include "Lyric/core/RadioPlanner.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace lyric::core {

const char* segmentName(Segment s) {
    switch (s) {
    case Segment::Close: return "close";
    case Segment::Adjacent: return "adjacent";
    case Segment::Explore: return "explore";
    }
    return "close";
}

RadioStage RadioSession::stage(const PulseConfig& config) const {
    if (playedCount < config.radioStageAdjacentAfter) return RadioStage::CloseMatches;
    if (playedCount < config.radioStageExploreAfter) return RadioStage::AdjacentDiscovery;
    return RadioStage::Exploration;
}

RadioMix radioMix(const RadioSession& session, const PulseConfig& config) {
    RadioMix mix;
    switch (session.stage(config)) {
    case RadioStage::CloseMatches: mix = {0.80, 0.20, 0.0}; break;
    case RadioStage::AdjacentDiscovery: mix = {0.55, 0.35, 0.10}; break;
    case RadioStage::Exploration: mix = {config.radioCloseRatio, config.radioAdjacentRatio, config.radioExploreRatio}; break;
    }
    // Scale the exploring by how it has been received, and give what it gives up to the other two in proportion.
    const double bias = std::clamp(session.exploreBias, 0.2, 2.0);
    const double explore = std::min(0.35, mix.explore * bias);
    const double rest = mix.close + mix.adjacent;
    const double freed = mix.explore - explore;
    if (rest > 0.0) {
        mix.close += freed * mix.close / rest;
        mix.adjacent += freed * mix.adjacent / rest;
    }
    mix.explore = explore;
    return mix;
}

namespace {

Segment classify(const RecommendationScore& s, const PulseConfig& config) {
    if (s.parts.closeness >= 0.62) return Segment::Close;
    const bool newAndFitting = s.parts.discovery.value >= 0.45;
    if (newAndFitting && s.parts.closeness < 0.6 && s.confidence >= config.minCandidateConfidence && s.score >= config.minExploreScore)
        return Segment::Explore;
    return Segment::Adjacent;
}

double lambdaFor(Segment s, const PulseConfig& c) {
    return s == Segment::Close ? c.mmrLambdaClose : (s == Segment::Adjacent ? c.mmrLambdaAdjacent : c.mmrLambdaExplore);
}

} // namespace

std::vector<RadioPick> planRadioBatch(const RadioSession& session, const std::vector<RecommendationCandidate>& candidates,
                                      const RecommendationContext& ctxIn, std::size_t count) {
    const PulseConfig& cfg = ctxIn.config;
    RecommendationContext ctx = ctxIn;
    for (const std::string& id : session.queuedIds) ctx.excludedIds.insert(id);   // never offer the same recording twice
    if (!session.seedCanonicalId.empty()) ctx.excludedIds.insert(session.seedCanonicalId);

    // 1 + 2: score, filter, classify.
    std::vector<RecommendationScore> scores(candidates.size());
    std::vector<double> relevance(candidates.size(), 0.0);
    std::vector<Segment> segment(candidates.size(), Segment::Adjacent);
    std::vector<std::size_t> byScore;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        scores[i] = scoreCandidate(candidates[i], ctx);
        if (!scores[i].accepted) continue;
        relevance[i] = scores[i].score;
        segment[i] = classify(scores[i], cfg);
        byScore.push_back(i);
    }
    std::sort(byScore.begin(), byScore.end(), [&](std::size_t a, std::size_t b) { return scores[a].score != scores[b].score ? scores[a].score > scores[b].score : a < b; });

    // 3: the shares.
    const RadioMix mix = radioMix(session, cfg);
    std::size_t nExplore = static_cast<std::size_t>(std::lround(mix.explore * static_cast<double>(count)));
    std::size_t nClose = static_cast<std::size_t>(std::lround(mix.close * static_cast<double>(count)));
    if (nExplore + nClose > count) nClose = count - nExplore;
    std::size_t nAdjacent = count - nExplore - nClose;

    std::vector<std::size_t> chosen;
    std::vector<Segment> chosenSegment;
    auto poolOf = [&](Segment s) {
        std::vector<std::size_t> pool;
        for (std::size_t i : byScore) {
            if (segment[i] != s) continue;
            if (std::find(chosen.begin(), chosen.end(), i) != chosen.end()) continue;
            pool.push_back(i);
        }
        return pool;
    };
    auto take = [&](Segment s, std::size_t n, const std::vector<std::size_t>& pool) {
        if (n == 0 || pool.empty()) return;
        DiversityOptions o;
        o.count = n;
        o.lambda = lambdaFor(s, cfg);
        o.maxConsecutiveSameArtist = cfg.maxConsecutiveSameArtist;
        o.maxPerArtist = cfg.maxPerArtistInBatch;
        o.maxPerAlbum = cfg.maxPerAlbumInBatch;
        o.precedingArtists = session.recentArtists;
        o.alreadySelected = chosen;
        for (std::size_t i : selectDiverse(candidates, relevance, pool, o, cfg)) {
            chosen.push_back(i);
            chosenSegment.push_back(s);
        }
    };
    take(Segment::Close, nClose, poolOf(Segment::Close));
    take(Segment::Adjacent, nAdjacent, poolOf(Segment::Adjacent));
    take(Segment::Explore, nExplore, poolOf(Segment::Explore));

    // 4: shortfalls are filled by the neighbours, best first, as long as it is quality enough.
    if (chosen.size() < count) {
        auto fillFrom = [&](Segment s) {
            if (chosen.size() >= count) return;
            take(s, count - chosen.size(), poolOf(s));
        };
        fillFrom(Segment::Adjacent);
        fillFrom(Segment::Close);
        // An exploratory pick only ever fills its own share (it had to pass the quality bar to be one).
    }

    // 5: order by continuity with the exploratory picks spread out.
    struct Entry { std::size_t index; Segment segment; };
    std::vector<Entry> pending;
    for (std::size_t k = 0; k < chosen.size(); ++k) pending.push_back({chosen[k], chosenSegment[k]});

    std::vector<RadioPick> ordered;
    RecommendationCandidate previous;      // what the next song should sound like (the seed / the last played)
    bool havePrevious = false;
    std::string lastArtist = session.recentArtists.empty() ? std::string() : session.recentArtists.back();
    int placedClose = 0, placedAdjacent = 0, placedExplore = 0;
    const double total = std::max<std::size_t>(1, pending.size());
    auto simToPrevious = [&](std::size_t i) {
        if (!havePrevious) return scores[i].score;
        return candidateSimilarity(candidates[i], previous, cfg) * 0.5 + scores[i].score * 0.5;
    };
    while (!pending.empty()) {
        // Which kind is furthest behind its share, with the rules: no exploring first, none twice in a row.
        auto deficit = [&](Segment s) {
            int have = s == Segment::Close ? placedClose : (s == Segment::Adjacent ? placedAdjacent : placedExplore);
            const std::size_t want = s == Segment::Close ? nClose : (s == Segment::Adjacent ? nAdjacent : nExplore);
            return static_cast<double>(want) / total - static_cast<double>(have) / total;
        };
        const bool exploreAllowed = !ordered.empty() && ordered.back().segment != Segment::Explore;
        Segment want = Segment::Close;
        double bestDeficit = -1e9;
        for (Segment s : {Segment::Close, Segment::Adjacent, Segment::Explore}) {
            const bool available = std::any_of(pending.begin(), pending.end(), [&](const Entry& e) { return e.segment == s; });
            if (!available) continue;
            if (s == Segment::Explore && !exploreAllowed && std::any_of(pending.begin(), pending.end(), [](const Entry& e) { return e.segment != Segment::Explore; })) continue;
            const double d = deficit(s);
            if (d > bestDeficit + 1e-9) { bestDeficit = d; want = s; }
        }
        // The nearest-sounding of that kind, avoiding the same artist as the one before.
        std::size_t bestPos = pending.size();
        double bestSim = -1e9;
        for (std::size_t pos = 0; pos < pending.size(); ++pos) {
            if (pending[pos].segment != want) continue;
            double sim = simToPrevious(pending[pos].index);
            if (!lastArtist.empty() && candidates[pending[pos].index].artistKey() == lastArtist) sim -= 0.4;
            if (sim > bestSim) { bestSim = sim; bestPos = pos; }
        }
        if (bestPos == pending.size()) bestPos = 0;
        const Entry e = pending[bestPos];
        pending.erase(pending.begin() + static_cast<std::ptrdiff_t>(bestPos));
        ordered.push_back({e.index, e.segment, scores[e.index]});
        (e.segment == Segment::Close ? placedClose : (e.segment == Segment::Adjacent ? placedAdjacent : placedExplore))++;
        previous = candidates[e.index];
        havePrevious = true;
        lastArtist = candidates[e.index].artistKey();
    }
    return ordered;
}

void commitRadioBatch(RadioSession& session, const std::vector<RecommendationCandidate>& candidates, const std::vector<RadioPick>& batch) {
    for (const RadioPick& pick : batch) {
        const std::string& id = candidates[pick.candidate].identity.canonicalId;
        session.queuedIds.push_back(id);
        session.segmentOf[id] = pick.segment;
    }
    if (session.queuedIds.size() > 400) session.queuedIds.erase(session.queuedIds.begin(), session.queuedIds.begin() + 100);
}

void noteRadioPlayed(RadioSession& session, const RecommendationCandidate& played) {
    ++session.playedCount;
    session.recentArtists.push_back(played.artistKey());
    if (session.recentArtists.size() > 12) session.recentArtists.erase(session.recentArtists.begin());
}

void recordRadioFeedback(RadioSession& session, const std::string& id, ListeningEventType type, double fraction) {
    const auto it = session.segmentOf.find(id);
    if (it == session.segmentOf.end() || it->second != Segment::Explore) return;
    const bool good = type == ListeningEventType::Completed || type == ListeningEventType::Liked || type == ListeningEventType::Saved || type == ListeningEventType::Replayed;
    const bool bad = type == ListeningEventType::Disliked || (type == ListeningEventType::Skipped && fraction < 0.3);
    if (good) { ++session.exploreGood; session.exploreBias = std::min(2.0, session.exploreBias * 1.25); }
    else if (bad) { ++session.exploreBad; session.exploreBias = std::max(0.2, session.exploreBias * 0.6); }
}

} // namespace lyric::core
