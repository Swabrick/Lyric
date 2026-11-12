// Lyric Pulse, phases 2-6: features, taste, ranking, variety, Song Radio, playlists and the store.

#include "Lyric/core/PlaylistGenerator.hpp"
#include "Lyric/core/PulseStore.hpp"
#include "Lyric/core/RadioPlanner.hpp"
#include "Lyric/core/RecommendationRanker.hpp"
#include "Lyric/core/TasteProfile.hpp"
#include "Lyric/core/TrackFeatureSet.hpp"
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <set>
#include <sqlite3.h>

// The fixtures below build candidates from partly filled aggregates on purpose (a song with only a title and an artist).
#if defined(__clang__)
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#elif defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif

using namespace lyric::core;

namespace {

constexpr std::int64_t kNow = 1'800'000'000;

struct Make {
    std::string title, artist, genre;
    double energy = -1.0, bpm = 0.0;
    std::int64_t ms = 200000;
    std::string origin = "radio";
    double rank = 0.5;
    int year = 0;
    std::string mood;
    bool isExplicit = false;
};

RecommendationCandidate cand(const Make& m, int n = 0) {
    RecommendationCandidate c;
    c.identity = makeIdentity({m.title, m.artist, "", "", m.ms});
    c.source = {"youtube", "id" + std::to_string(n) + m.title};
    c.features = featuresFromOnline(m.title, m.artist, m.genre, m.ms, m.year);
    if (m.energy >= 0.0) { c.features.energy = m.energy; c.features.provenance["energy"] = "analysis"; }
    if (m.bpm > 0.0) { c.features.bpm = m.bpm; c.features.provenance["bpm"] = "analysis"; }
    if (!m.mood.empty()) { c.features.mood = m.mood; c.features.provenance["mood"] = "analysis"; }
    c.features.confidence = featureConfidence(c.features);
    c.origin = m.origin;
    c.originRank = m.rank;
    c.explicitContent = m.isExplicit;
    return c;
}

RecommendationContext contextFor(const RecommendationCandidate& seed) {
    RecommendationContext ctx;
    ctx.seed = seed.features;
    ctx.seedIdentity = seed.identity;
    ctx.now = kNow;
    return ctx;
}

ListeningEvent ev(const std::string& artist, ListeningEventType type, double fraction = 1.0, std::int64_t ts = kNow - 3600, const std::string& genre = "") {
    ListeningEvent e;
    e.canonicalTrackId = "rec:" + artist + std::to_string(ts);
    e.type = type;
    e.timestamp = ts;
    e.listenedFraction = fraction;
    e.artist = artist;
    e.genre = genre;
    return e;
}

// ---------------------------------------------------------------- features

TEST(PulseFeatureTest, UnknownFactsAreSkippedNotScoredAsZero) {
    TrackFeatureSet a, b;
    a.genres = {"Hip-Hop"}; b.genres = {"Hip-Hop"};
    a.provenance["genre"] = b.provenance["genre"] = "tags";
    const auto onlyGenre = compareFeatures(a, b);
    EXPECT_GT(onlyGenre.score, 0.95);
    EXPECT_LT(onlyGenre.confidence, 0.5) << "one shared fact is thin evidence";

    TrackFeatureSet none1, none2;
    const auto nothing = compareFeatures(none1, none2);
    EXPECT_EQ(nothing.confidence, 0.0);
    EXPECT_DOUBLE_EQ(nothing.score, 0.5);
}

TEST(PulseFeatureTest, TempoMatchesAtHalfAndDoubleSpeed) {
    TrackFeatureSet a, b, c;
    for (auto* f : {&a, &b, &c}) f->provenance["bpm"] = "analysis";
    a.bpm = 140; b.bpm = 70; c.bpm = 100;
    EXPECT_GT(compareFeatures(a, b).score, compareFeatures(a, c).score);
}

TEST(PulseFeatureTest, MoreTrustedSourcesWin) {
    TrackFeatureSet guess;
    guess.genres = {"Pop"};
    guess.provenance["genre"] = "inferred";
    TrackFeatureSet tags;
    tags.genres = {"Hip-Hop"};
    tags.provenance["genre"] = "tags";
    EXPECT_EQ(mergeFeatures(guess, tags).genres[0], "Hip-Hop");
    EXPECT_EQ(mergeFeatures(tags, guess).genres[0], "Hip-Hop") << "a guess never overwrites a tag";
    EXPECT_GT(sourceTrust("tags"), sourceTrust("provider"));
    EXPECT_GT(sourceTrust("provider"), sourceTrust("inferred"));
}

// ---------------------------------------------------------------- taste

TEST(PulseTasteTest, OneSkipDoesNotRemoveATaste) {
    std::vector<ListeningEvent> events;
    for (int i = 0; i < 6; ++i) events.push_back(ev("drake", ListeningEventType::Completed, 1.0, kNow - 1000 - i));
    events.push_back(ev("drake", ListeningEventType::Skipped, 0.05));
    const auto p = buildLongTermTaste(events, kNow);
    EXPECT_GT(p.artistAffinity("drake"), 0.8);
    EXPECT_FALSE(p.dislikes("drake"));
}

TEST(PulseTasteTest, ExplicitDislikeOutweighsInferredBehaviour) {
    std::vector<ListeningEvent> events;
    for (int i = 0; i < 4; ++i) events.push_back(ev("artist x", ListeningEventType::Completed, 1.0, kNow - 5000 - i));
    events.push_back(ev("artist x", ListeningEventType::Disliked));
    const auto p = buildLongTermTaste(events, kNow);
    EXPECT_TRUE(p.dislikes("artist x"));
}

TEST(PulseTasteTest, RepeatedEarlySkipsMarkAnArtistDisliked) {
    std::vector<ListeningEvent> events;
    for (int i = 0; i < 5; ++i) events.push_back(ev("artist y", ListeningEventType::Skipped, 0.05, kNow - 100 - i));
    const auto p = buildLongTermTaste(events, kNow);
    EXPECT_TRUE(p.dislikes("artist y"));
    // two skips are not enough
    std::vector<ListeningEvent> few{ev("artist z", ListeningEventType::Skipped, 0.05), ev("artist z", ListeningEventType::Skipped, 0.05)};
    EXPECT_FALSE(buildLongTermTaste(few, kNow).dislikes("artist z"));
}

TEST(PulseTasteTest, OldEventsFadeAndTheSessionProfileFadesFaster) {
    std::vector<ListeningEvent> events;
    ListeningEvent old = ev("old artist", ListeningEventType::Liked, 1.0, kNow - 200LL * 86400);
    old.sessionId = "s1";
    ListeningEvent recent = ev("new artist", ListeningEventType::Liked, 1.0, kNow - 3600);
    recent.sessionId = "s1";
    events = {old, recent};
    const auto p = buildLongTermTaste(events, kNow);
    EXPECT_GT(p.artistAffinity("new artist"), p.artistAffinity("old artist") * 3.0);
    EXPECT_TRUE(p.knowsArtist("old artist")) << "still known, only counted for less";

    ListeningEvent otherSession = ev("elsewhere", ListeningEventType::Liked);
    otherSession.sessionId = "s2";
    events.push_back(otherSession);
    const auto session = buildSessionTaste(events, "s1", kNow);
    EXPECT_FALSE(session.knowsArtist("elsewhere"));
}

TEST(PulseTasteTest, ExplorationOutcomesSetOpenness) {
    std::vector<ListeningEvent> good, bad;
    for (int i = 0; i < 6; ++i) {
        auto g = ev("g" + std::to_string(i), ListeningEventType::Completed); g.context = "radio:explore"; good.push_back(g);
        auto b = ev("b" + std::to_string(i), ListeningEventType::Skipped, 0.05); b.context = "radio:explore"; bad.push_back(b);
    }
    EXPECT_GT(buildLongTermTaste(good, kNow).discoveryOpenness, 0.7);
    EXPECT_LT(buildLongTermTaste(bad, kNow).discoveryOpenness, 0.3);
    EXPECT_DOUBLE_EQ(buildLongTermTaste({}, kNow).discoveryOpenness, 0.5);
}

TEST(PulseTasteTest, ConfidenceGrowsWithEvidence) {
    EXPECT_EQ(buildLongTermTaste({}, kNow).profileConfidence, 0.0);
    std::vector<ListeningEvent> events;
    for (int i = 0; i < 30; ++i) events.push_back(ev("a" + std::to_string(i % 5), ListeningEventType::Completed, 1.0, kNow - 100 - i));
    EXPECT_GT(buildLongTermTaste(events, kNow).profileConfidence, 0.9);
}

TEST(PulseTasteTest, EventValuesFollowTheBehaviourTable) {
    EXPECT_DOUBLE_EQ(eventValue(ev("a", ListeningEventType::Liked)), 2.5);
    EXPECT_DOUBLE_EQ(eventValue(ev("a", ListeningEventType::Disliked)), -3.0);
    EXPECT_LT(eventValue(ev("a", ListeningEventType::Skipped, 0.05)), eventValue(ev("a", ListeningEventType::Skipped, 0.4)));
    EXPECT_GT(eventValue(ev("a", ListeningEventType::Skipped, 0.4)), eventValue(ev("a", ListeningEventType::Disliked)));
    EXPECT_NEAR(eventValue(ev("a", ListeningEventType::Skipped, 0.9)), 0.0, 0.1) << "a late skip says almost nothing";
    EXPECT_EQ(eventTypeFromName(eventTypeName(ListeningEventType::Replayed)), ListeningEventType::Replayed);
}

// ---------------------------------------------------------------- ranking

TEST(PulseRankerTest, HardFiltersNeverRecommend) {
    const auto seed = cand({"Seed", "Drake", "Hip-Hop"});
    auto ctx = contextFor(seed);
    ctx.allowExplicit = false;
    ctx.longTerm = buildLongTermTaste({ev("hated", ListeningEventType::Disliked)}, kNow);
    ctx.excludedIds.insert(cand({"Queued", "Future", "Hip-Hop"}).identity.canonicalId);
    ctx.recentIdentities.push_back(cand({"Just Played", "Migos", "Hip-Hop"}).identity);

    std::string why;
    EXPECT_FALSE(passesHardFilters(cand({"Queued", "Future", "Hip-Hop"}), ctx, &why)); EXPECT_EQ(why, "already-queued");
    EXPECT_FALSE(passesHardFilters(cand({"Dirty", "Future", "Hip-Hop", -1, 0, 200000, "radio", 0.5, 0, "", true}), ctx, &why)); EXPECT_EQ(why, "explicit");
    EXPECT_FALSE(passesHardFilters(cand({"Anything", "Hated", "Hip-Hop"}), ctx, &why)); EXPECT_EQ(why, "disliked-artist");
    EXPECT_FALSE(passesHardFilters(cand({"Just Played (Live)", "Migos", "Hip-Hop"}), ctx, &why)); EXPECT_EQ(why, "same-song-as-recent");
    EXPECT_FALSE(passesHardFilters(cand({"Seed (Sped Up)", "Drake", "Hip-Hop"}), ctx, &why)) << "another version of the seed";
    auto unplayable = cand({"X", "Y", "Pop"}); unplayable.playable = false;
    EXPECT_FALSE(passesHardFilters(unplayable, ctx, &why)); EXPECT_EQ(why, "unplayable");
    EXPECT_TRUE(passesHardFilters(cand({"Fine", "Future", "Hip-Hop"}), ctx, &why));
}

TEST(PulseRankerTest, ABetterFitScoresHigher) {
    const auto seed = cand({"Seed", "Drake", "Hip-Hop", 0.7, 140, 200000, "radio", 0.0, 0, "Energetic"});
    auto ctx = contextFor(seed);
    const auto good = scoreCandidate(cand({"A", "Future", "Hip-Hop", 0.72, 142, 200000, "radio", 0.9, 0, "Energetic"}), ctx);
    const auto poor = scoreCandidate(cand({"B", "Enya", "Classical", 0.1, 70, 200000, "search", 0.1, 0, "Chill"}), ctx);
    EXPECT_GT(good.score, poor.score + 0.15);
    EXPECT_TRUE(good.accepted);
}

TEST(PulseRankerTest, MissingFeaturesDoNotDragTheScoreToZero) {
    const auto seed = cand({"Seed", "Drake", "Hip-Hop"});
    auto ctx = contextFor(seed);
    const auto bare = scoreCandidate(cand({"A", "Future", "", -1, 0, 200000, "radio", 0.9}), ctx);
    EXPECT_GT(bare.score, 0.4) << "an unanalysed song the source ranked first is still a fair candidate";
    EXPECT_LT(bare.confidence, 0.6) << "but the ranker knows it is guessing";
}

TEST(PulseRankerTest, TasteMovesTheScore) {
    const auto seed = cand({"Seed", "Drake", "Hip-Hop"});
    auto liked = contextFor(seed);
    std::vector<ListeningEvent> events;
    for (int i = 0; i < 8; ++i) events.push_back(ev("future", ListeningEventType::Liked, 1.0, kNow - 100 - i, "Hip-Hop"));
    liked.longTerm = buildLongTermTaste(events, kNow);
    auto neutral = contextFor(seed);
    const auto c = cand({"A", "Future", "Hip-Hop", -1, 0, 200000, "radio", 0.5});
    EXPECT_GT(scoreCandidate(c, liked).score, scoreCandidate(c, neutral).score);
    const auto reasons = scoreCandidate(c, liked).reasons;
    EXPECT_NE(std::find(reasons.begin(), reasons.end(), "matches_your_taste"), reasons.end());
}

TEST(PulseRankerTest, ANewArtistThatFitsEarnsDiscoveryValue) {
    const auto seed = cand({"Seed", "Drake", "Hip-Hop", 0.7, 140});
    auto ctx = contextFor(seed);
    std::vector<ListeningEvent> events;
    for (int i = 0; i < 5; ++i) events.push_back(ev("future", ListeningEventType::Completed, 1.0, kNow - 100 - i));
    ctx.longTerm = buildLongTermTaste(events, kNow);
    const auto unfamiliar = scoreCandidate(cand({"A", "Brand New", "Hip-Hop", 0.7, 140, 200000, "radio", 0.9}), ctx);
    const auto familiar = scoreCandidate(cand({"B", "Future", "Hip-Hop", 0.7, 140, 200000, "radio", 0.9}), ctx);
    EXPECT_GT(unfamiliar.parts.discovery.value, 0.5);
    EXPECT_LT(familiar.parts.discovery.value, 0.2);
    // ...but not for an unfamiliar artist that does not fit at all.
    const auto offbeat = scoreCandidate(cand({"C", "Random", "Classical", 0.1, 60, 200000, "search", 0.0}), ctx);
    EXPECT_LT(offbeat.parts.discovery.value, 0.2);
}

TEST(PulseRankerTest, TheArtistThatIsPlayingIsNotANewArtist) {
    const auto seed = cand({"Seed", "The Weeknd", "Pop", 0.7, 135});
    auto ctx = contextFor(seed);
    const auto c = cand({"Another", "The Weeknd", "Pop", 0.7, 135, 200000, "radio", 0.9});
    const auto unknown = scoreCandidate(c, ctx);
    EXPECT_GT(unknown.parts.discovery.value, 0.5) << "without that, the artist of the seed would look like a discovery";
    ctx.session.heardArtists.insert("the weeknd");   // what the app does for the seed and for what played lately
    const auto known = scoreCandidate(c, ctx);
    EXPECT_LT(known.parts.discovery.value, 0.2);
}

TEST(PulseRankerTest, RecentlyShownCardsAreScoredDown) {
    const auto seed = cand({"Seed", "Drake", "Hip-Hop"});
    auto ctx = contextFor(seed);
    auto shown = cand({"A", "Future", "Hip-Hop"});
    shown.lastExposedAt = kNow - 3600;
    shown.exposureCount = 2;
    EXPECT_LT(scoreCandidate(shown, ctx).parts.freshness.value, scoreCandidate(cand({"A", "Future", "Hip-Hop"}), ctx).parts.freshness.value);
}

// ---------------------------------------------------------------- variety

TEST(PulseDiversityTest, LimitsPerArtistAndInARow) {
    std::vector<RecommendationCandidate> c;
    std::vector<double> rel;
    for (int i = 0; i < 6; ++i) { c.push_back(cand({"Song " + std::to_string(i), "Same Artist", "Pop"}, i)); rel.push_back(0.9 - i * 0.01); }
    for (int i = 0; i < 4; ++i) { c.push_back(cand({"Other " + std::to_string(i), "Artist " + std::to_string(i), "Pop"}, 10 + i)); rel.push_back(0.5); }
    std::vector<std::size_t> pool(c.size());
    for (std::size_t i = 0; i < pool.size(); ++i) pool[i] = i;
    DiversityOptions o;
    o.count = 8;
    o.lambda = 0.9;
    o.maxPerArtist = 2;
    const auto chosen = selectDiverse(c, rel, pool, o, PulseConfig{});
    std::map<std::string, int> per;
    for (auto i : chosen) ++per[c[i].artistKey()];
    for (const auto& [a, n] : per) EXPECT_LE(n, 2) << a;
    EXPECT_EQ(chosen.size(), 6u) << "2 of the dominant artist + the 4 others; nothing else is allowed";
}

TEST(PulseDiversityTest, NeverTwoVersionsOfOneSong) {
    std::vector<RecommendationCandidate> c{cand({"Hit", "A", "Pop"}, 1), cand({"Hit (Live)", "A", "Pop"}, 2), cand({"Other", "B", "Pop"}, 3)};
    std::vector<double> rel{0.9, 0.88, 0.5};
    DiversityOptions o; o.count = 3; o.lambda = 1.0;
    const auto chosen = selectDiverse(c, rel, {0, 1, 2}, o, PulseConfig{});
    EXPECT_EQ(chosen.size(), 2u);
}

TEST(PulseDiversityTest, LowerLambdaSpreadsTheBatch) {
    // Two near-identical high scorers and one different, slightly lower one: with variety wanted the different one comes second.
    std::vector<RecommendationCandidate> c{
        cand({"A", "X", "Hip-Hop", 0.8, 140}, 1), cand({"B", "Y", "Hip-Hop", 0.8, 141}, 2), cand({"C", "Z", "Jazz", 0.3, 90}, 3)};
    std::vector<double> rel{0.90, 0.89, 0.80};
    DiversityOptions o; o.count = 2; o.lambda = 0.5;
    const auto chosen = selectDiverse(c, rel, {0, 1, 2}, o, PulseConfig{});
    ASSERT_EQ(chosen.size(), 2u);
    EXPECT_EQ(chosen[0], 0u);
    EXPECT_EQ(chosen[1], 2u);
}

// ---------------------------------------------------------------- Song Radio

std::vector<RecommendationCandidate> pool(int n, const std::string& genre = "Hip-Hop") {
    std::vector<RecommendationCandidate> out;
    for (int i = 0; i < n; ++i) {
        Make m{"Track " + std::to_string(i), "Artist " + std::to_string(i % 15), genre, 0.6 + (i % 5) * 0.05, 130.0 + i % 9};
        m.rank = 1.0 - static_cast<double>(i) / n;
        out.push_back(cand(m, i));
    }
    return out;
}

TEST(PulseRadioTest, TheMixWidensWithTheStage) {
    PulseConfig cfg;
    RadioSession s;
    EXPECT_EQ(s.stage(cfg), RadioStage::CloseMatches);
    EXPECT_DOUBLE_EQ(radioMix(s, cfg).explore, 0.0) << "no exploring at the start";
    s.playedCount = 4;
    EXPECT_EQ(s.stage(cfg), RadioStage::AdjacentDiscovery);
    EXPECT_GT(radioMix(s, cfg).explore, 0.0);
    s.playedCount = 10;
    EXPECT_EQ(s.stage(cfg), RadioStage::Exploration);
    const auto mix = radioMix(s, cfg);
    EXPECT_NEAR(mix.close + mix.adjacent + mix.explore, 1.0, 1e-9);
    EXPECT_NEAR(mix.explore, cfg.radioExploreRatio, 1e-9);
}

TEST(PulseRadioTest, ExplorationFollowsHowItIsReceived) {
    PulseConfig cfg;
    RadioSession s; s.playedCount = 10;
    const double base = radioMix(s, cfg).explore;
    s.segmentOf["x"] = Segment::Explore;
    recordRadioFeedback(s, "x", ListeningEventType::Skipped, 0.05);
    recordRadioFeedback(s, "x", ListeningEventType::Skipped, 0.05);
    EXPECT_LT(radioMix(s, cfg).explore, base * 0.5);
    RadioSession t; t.playedCount = 10;
    t.segmentOf["y"] = Segment::Explore;
    recordRadioFeedback(t, "y", ListeningEventType::Liked, 1.0);
    recordRadioFeedback(t, "y", ListeningEventType::Completed, 1.0);
    EXPECT_GT(radioMix(t, cfg).explore, base);
    // feedback on a close pick never changes the exploration share
    RadioSession u; u.playedCount = 10; u.segmentOf["z"] = Segment::Close;
    recordRadioFeedback(u, "z", ListeningEventType::Skipped, 0.0);
    EXPECT_DOUBLE_EQ(radioMix(u, cfg).explore, base);
}

TEST(PulseRadioTest, ABatchIsVariedUniqueAndOrderedWithoutRepeats) {
    auto candidates = pool(60);
    const auto seed = cand({"Seed", "Drake", "Hip-Hop", 0.7, 135, 200000, "radio", 0.0});
    auto ctx = contextFor(seed);
    RadioSession s; s.playedCount = 10; s.seedCanonicalId = seed.identity.canonicalId;
    const auto batch = planRadioBatch(s, candidates, ctx, 12);
    ASSERT_EQ(batch.size(), 12u);
    std::set<std::string> ids;
    std::map<std::string, int> perArtist;
    for (std::size_t k = 0; k < batch.size(); ++k) {
        const auto& c = candidates[batch[k].candidate];
        EXPECT_TRUE(ids.insert(c.identity.canonicalId).second) << "duplicate recording";
        ++perArtist[c.artistKey()];
        if (k > 0) EXPECT_NE(c.artistKey(), candidates[batch[k - 1].candidate].artistKey()) << "same artist twice in a row";
    }
    for (const auto& [a, n] : perArtist) EXPECT_LE(n, 2) << a;
}

TEST(PulseRadioTest, NoExploringAtTheStartAndNeverFirstOrTwiceInARow) {
    // A mix of near and far candidates.
    std::vector<RecommendationCandidate> candidates;
    for (int i = 0; i < 30; ++i) candidates.push_back(cand({"Near " + std::to_string(i), "Near Artist " + std::to_string(i), "Hip-Hop", 0.7, 135, 200000, "radio", 0.9 - i * 0.01}, i));
    for (int i = 0; i < 30; ++i) candidates.push_back(cand({"Far " + std::to_string(i), "Far Artist " + std::to_string(i), "Hip-Hop", 0.55, 125, 200000, "radio", 0.5}, 100 + i));
    const auto seed = cand({"Seed", "Drake", "Hip-Hop", 0.7, 135});
    auto ctx = contextFor(seed);

    RadioSession fresh;
    for (const auto& pick : planRadioBatch(fresh, candidates, ctx, 10)) EXPECT_NE(pick.segment, Segment::Explore);

    RadioSession later; later.playedCount = 12;
    const auto batch = planRadioBatch(later, candidates, ctx, 12);
    ASSERT_FALSE(batch.empty());
    EXPECT_NE(batch.front().segment, Segment::Explore);
    for (std::size_t k = 1; k < batch.size(); ++k)
        EXPECT_FALSE(batch[k].segment == Segment::Explore && batch[k - 1].segment == Segment::Explore) << "two exploratory picks in a row";
}

TEST(PulseRadioTest, WhatWasQueuedIsNeverOfferedAgain) {
    auto candidates = pool(40);
    const auto seed = cand({"Seed", "Drake", "Hip-Hop", 0.7, 135});
    auto ctx = contextFor(seed);
    RadioSession s; s.playedCount = 10;
    const auto first = planRadioBatch(s, candidates, ctx, 12);
    commitRadioBatch(s, candidates, first);
    const auto second = planRadioBatch(s, candidates, ctx, 12);
    std::set<std::size_t> a; for (const auto& p : first) a.insert(p.candidate);
    for (const auto& p : second) EXPECT_FALSE(a.count(p.candidate)) << "repeated recording";
}

TEST(PulseRadioTest, AShortPoolGivesAShortBatchNotJunk) {
    auto candidates = pool(5);
    candidates.push_back(cand({"Wrong", "Nobody", "Classical", 0.05, 50, 200000, "search", 0.0}, 99));
    for (auto& c : candidates) if (c.artistKey() == "nobody") c.explicitContent = true;
    const auto seed = cand({"Seed", "Drake", "Hip-Hop", 0.7, 135});
    auto ctx = contextFor(seed);
    ctx.allowExplicit = false;
    RadioSession s; s.playedCount = 10;
    const auto batch = planRadioBatch(s, candidates, ctx, 12);
    EXPECT_EQ(batch.size(), 5u);
    for (const auto& p : batch) EXPECT_FALSE(candidates[p.candidate].explicitContent);
}

TEST(PulseRadioTest, VersionsOfTheSeedOrOfRecentSongsAreNeverQueued) {
    std::vector<RecommendationCandidate> candidates{
        cand({"Seed (Live)", "Drake", "Hip-Hop", 0.7, 135, 200000, "radio", 1.0}, 1),
        cand({"Fresh One", "Future", "Hip-Hop", 0.7, 135, 200000, "radio", 0.8}, 2)};
    const auto seed = cand({"Seed", "Drake", "Hip-Hop", 0.7, 135});
    auto ctx = contextFor(seed);
    RadioSession s; s.playedCount = 5;
    const auto batch = planRadioBatch(s, candidates, ctx, 5);
    ASSERT_EQ(batch.size(), 1u);
    EXPECT_EQ(batch[0].candidate, 1u);
}

TEST(PulseRadioTest, TheSameBatchIsProducedForTheSameInput) {
    auto candidates = pool(50);
    const auto seed = cand({"Seed", "Drake", "Hip-Hop", 0.7, 135});
    auto ctx = contextFor(seed);
    RadioSession s; s.playedCount = 10;
    const auto a = planRadioBatch(s, candidates, ctx, 12);
    const auto b = planRadioBatch(s, candidates, ctx, 12);
    ASSERT_EQ(a.size(), b.size());
    for (std::size_t i = 0; i < a.size(); ++i) EXPECT_EQ(a[i].candidate, b[i].candidate);
}

// ---------------------------------------------------------------- playlists

std::vector<RecommendationCandidate> playlistPool() {
    std::vector<RecommendationCandidate> out;
    for (int i = 0; i < 60; ++i) {
        Make m{"Song " + std::to_string(i), "Artist " + std::to_string(i % 20), i < 40 ? "Hip-Hop" : "Classical", 0.2 + (i % 8) * 0.1, 80.0 + (i % 8) * 12.0};
        m.rank = 1.0 - i / 60.0;
        out.push_back(cand(m, i));
    }
    return out;
}

TEST(PulsePlaylistTest, TheRequestIsReadFromWords) {
    const auto a = parseIntent("late night chill hip hop, mostly new artists, 25 songs");
    EXPECT_EQ(a.activity, "late-night");
    ASSERT_FALSE(a.genres.empty());
    EXPECT_EQ(a.genres[0], "Hip-Hop");
    EXPECT_GE(a.discoveryRatio, 0.7);
    EXPECT_EQ(a.length, 25);
    EXPECT_TRUE(a.energyMax && *a.energyMax <= 0.6);
    const auto w = parseIntent("workout songs like Drake");
    EXPECT_EQ(w.activity, "workout");
    EXPECT_EQ(w.seedArtist, "drake");
    EXPECT_TRUE(w.energyMin && *w.energyMin >= 0.6);
    EXPECT_FALSE(parseIntent("no explicit pop").allowExplicit);
    EXPECT_LE(parseIntent("my favourites").discoveryRatio, 0.2);
}

TEST(PulsePlaylistTest, OnlyWhatFitsGetsInAndTheListIsNotPadded) {
    auto candidates = playlistPool();
    PlaylistIntent intent;
    intent.genres = {"Hip-Hop"};
    intent.length = 50;
    RecommendationContext ctx;
    ctx.now = kNow;
    const auto r = generatePlaylist(intent, candidates, ctx);
    EXPECT_FALSE(r.complete);
    EXPECT_FALSE(r.notes.empty());
    for (const auto& t : r.tracks) EXPECT_EQ(candidates[t.candidate].features.genres.at(0), "Hip-Hop") << "a classical track got into a hip-hop list";
    EXPECT_LE(r.tracks.size(), 40u);
}

TEST(PulsePlaylistTest, AtMostTwoPerArtistAndNoDuplicates) {
    auto candidates = playlistPool();
    PlaylistIntent intent; intent.genres = {"Hip-Hop"}; intent.length = 30; intent.discoveryRatio = 0.0;
    RecommendationContext ctx; ctx.now = kNow;
    const auto r = generatePlaylist(intent, candidates, ctx);
    std::map<std::string, int> per; std::set<std::string> ids;
    for (const auto& t : r.tracks) {
        ++per[candidates[t.candidate].artistKey()];
        EXPECT_TRUE(ids.insert(candidates[t.candidate].identity.canonicalId).second);
    }
    for (const auto& [a, n] : per) EXPECT_LE(n, 2) << a;
    for (std::size_t k = 1; k < r.tracks.size(); ++k)
        EXPECT_NE(candidates[r.tracks[k].candidate].artistKey(), candidates[r.tracks[k - 1].candidate].artistKey());
}

TEST(PulsePlaylistTest, AWorkoutRampsUpInEnergy) {
    auto candidates = playlistPool();
    const auto intent = parseIntent("workout hip hop 20 songs");
    RecommendationContext ctx; ctx.now = kNow;
    const auto r = generatePlaylist(intent, candidates, ctx);
    ASSERT_GE(r.tracks.size(), 12u);
    auto energy = [&](std::size_t k) { return *candidates[r.tracks[k].candidate].features.energy; };
    double firstHalf = 0, secondHalf = 0;
    const std::size_t n = r.tracks.size();
    for (std::size_t k = 0; k < n / 2; ++k) firstHalf += energy(k);
    for (std::size_t k = n / 2; k < n; ++k) secondHalf += energy(k);
    EXPECT_GT(secondHalf / static_cast<double>(n - n / 2), firstHalf / static_cast<double>(n / 2)) << "the second half should be more energetic";
    for (std::size_t k = 0; k < n; ++k) EXPECT_GE(energy(k), 0.55) << "too calm for a workout";
}

TEST(PulsePlaylistTest, LateNightGlidesDownward) {
    auto candidates = playlistPool();
    const auto intent = parseIntent("late night hip hop 20 songs");
    RecommendationContext ctx; ctx.now = kNow;
    const auto r = generatePlaylist(intent, candidates, ctx);
    ASSERT_GE(r.tracks.size(), 12u);
    auto energy = [&](std::size_t k) { return *candidates[r.tracks[k].candidate].features.energy; };
    const std::size_t n = r.tracks.size();
    double first = 0, last = 0;
    for (std::size_t k = 0; k < n / 3; ++k) first += energy(k);
    for (std::size_t k = n - n / 3; k < n; ++k) last += energy(k);
    EXPECT_GT(first, last) << "a late-night list should wind down";
}

TEST(PulsePlaylistTest, TheDiscoveryShareIsRespected) {
    auto candidates = playlistPool();
    RecommendationContext ctx; ctx.now = kNow;
    std::vector<ListeningEvent> events;
    for (int i = 0; i < 10; ++i) events.push_back(ev("artist " + std::to_string(i), ListeningEventType::Completed, 1.0, kNow - 100 - i));
    ctx.longTerm = buildLongTermTaste(events, kNow);   // artists 0..9 are known
    PlaylistIntent intent; intent.genres = {"Hip-Hop"}; intent.length = 20; intent.discoveryRatio = 0.5;
    const auto r = generatePlaylist(intent, candidates, ctx);
    int discovery = 0;
    for (const auto& t : r.tracks) discovery += t.discovery ? 1 : 0;
    EXPECT_NEAR(discovery, 10, 2);
}

TEST(PulsePlaylistTest, ExplicitSongsAreLeftOutWhenNotWanted) {
    auto candidates = playlistPool();
    for (std::size_t i = 0; i < candidates.size(); i += 2) candidates[i].explicitContent = true;
    PlaylistIntent intent; intent.genres = {"Hip-Hop"}; intent.length = 15; intent.allowExplicit = false;
    RecommendationContext ctx; ctx.now = kNow;
    for (const auto& t : generatePlaylist(intent, candidates, ctx).tracks) EXPECT_FALSE(candidates[t.candidate].explicitContent);
}

// ---------------------------------------------------------------- the store

TEST(PulseStoreTest, EventsRoundTripAndFeedTheProfile) {
    PulseStore store;
    ASSERT_TRUE(store.open(":memory:"));
    EXPECT_EQ(store.schemaVersion(), PulseStore::kSchemaVersion);
    for (int i = 0; i < 4; ++i) { auto e = ev("drake", ListeningEventType::Completed, 1.0, kNow - 100 - i, "Hip-Hop"); e.eventId = "e" + std::to_string(i); e.sessionId = "s"; store.addEvent(e); }
    EXPECT_EQ(store.eventCount(), 4u);
    const auto events = store.events();
    ASSERT_EQ(events.size(), 4u);
    EXPECT_EQ(events[0].artist, "drake");
    EXPECT_EQ(events[0].type, ListeningEventType::Completed);
    EXPECT_GT(buildLongTermTaste(events, kNow).artistAffinity("drake"), 0.5);
    EXPECT_EQ(store.events(kNow - 101).size(), 2u);
    EXPECT_EQ(store.events(0, 2).size(), 2u);
    store.addEvent(events[0]);   // the same event again replaces itself
    EXPECT_EQ(store.eventCount(), 4u);
}

TEST(PulseStoreTest, RecordingsAndUploadsAreKept) {
    PulseStore store;
    ASSERT_TRUE(store.open(":memory:"));
    const auto id = makeIdentity({"God's Plan", "Drake - Topic", "Scorpion", "", 198000});
    store.saveRecording(id, {"youtube", "AAA"});
    store.saveRecording(id, {"youtube", "BBB"});
    EXPECT_EQ(store.recordingCount(), 1u);
    EXPECT_EQ(store.canonicalOf({"youtube", "BBB"}), id.canonicalId);
    EXPECT_EQ(store.canonicalOf({"youtube", "ZZZ"}), "");
    const auto back = store.recording(id.canonicalId);
    ASSERT_TRUE(back);
    EXPECT_EQ(back->normalizedTitle, "gods plan");
    EXPECT_EQ(back->normalizedArtist, "drake");
    EXPECT_EQ(back->durationMs, 198000);
}

TEST(PulseStoreTest, ExposuresAreCountedAndTheListenerCanClearEverything) {
    PulseStore store;
    ASSERT_TRUE(store.open(":memory:"));
    store.addExposure("rec:1", "discover", kNow - 7200);
    store.addExposure("rec:1", "radio", kNow - 60);
    const auto e = store.exposure("rec:1", kNow - 3600);
    EXPECT_EQ(e.count, 1);
    EXPECT_EQ(e.last, kNow - 60);
    EXPECT_EQ(store.exposure("rec:1", 0).count, 2);
    store.addEvent(ev("a", ListeningEventType::Liked));
    store.saveRecording(makeIdentity({"S", "A", "", "", 0}), {"youtube", "1"});
    store.clearListeningData();
    EXPECT_EQ(store.eventCount(), 0u);
    EXPECT_EQ(store.exposure("rec:1", 0).count, 0);
    EXPECT_EQ(store.recordingCount(), 1u) << "identities are not listening data";
    store.clearAll();
    EXPECT_EQ(store.recordingCount(), 0u);
}

TEST(PulseStoreTest, ADatabaseFromANewerLyricIsRefusedNotDamaged) {
    const auto path = (std::filesystem::temp_directory_path() / "lyric_pulse_newer.sqlite3").string();
    std::filesystem::remove(path);
    {
        sqlite3* raw = nullptr;
        ASSERT_EQ(sqlite3_open(path.c_str(), &raw), SQLITE_OK);
        sqlite3_exec(raw, "CREATE TABLE keepme(x); PRAGMA user_version=99;", nullptr, nullptr, nullptr);
        sqlite3_close(raw);
    }
    PulseStore store;
    std::string error;
    EXPECT_FALSE(store.open(path, &error));
    EXPECT_NE(error.find("newer"), std::string::npos);
    EXPECT_FALSE(store.isOpen());
    sqlite3* raw = nullptr;
    sqlite3_open(path.c_str(), &raw);
    int version = 0;
    sqlite3_exec(raw, "PRAGMA user_version", [](void* v, int, char** a, char**) { *static_cast<int*>(v) = std::atoi(a[0]); return 0; }, &version, nullptr);
    sqlite3_close(raw);
    EXPECT_EQ(version, 99) << "the file must be left as it was";
    std::filesystem::remove(path);
}

TEST(PulseStoreTest, TheDatabaseSurvivesBeingReopened) {
    const auto path = (std::filesystem::temp_directory_path() / "lyric_pulse_reopen.sqlite3").string();
    std::filesystem::remove(path);
    {
        PulseStore store;
        ASSERT_TRUE(store.open(path));
        auto e = ev("drake", ListeningEventType::Liked); e.eventId = "x";
        store.addEvent(e);
    }
    PulseStore again;
    ASSERT_TRUE(again.open(path));
    EXPECT_EQ(again.eventCount(), 1u);
    again.close();
    std::filesystem::remove(path);
    std::filesystem::remove(path + "-wal");
    std::filesystem::remove(path + "-shm");
}

} // namespace
