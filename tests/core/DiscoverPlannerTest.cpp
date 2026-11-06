#include "Lyric/core/DiscoverPlanner.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <set>

using namespace lyric::core;

namespace {

PlannerInput withHistory(std::uint64_t seed) {
    PlannerInput in;
    in.seed = seed;
    in.year = 2026;
    in.month = 10;
    in.taste.artists = {{"Burna Boy", 9.0}, {"Adele", 5.0}, {"Drake", 4.0}, {"Sauti Sol", 3.0}, {"Rihanna", 2.0}};
    in.taste.genres = {{"Afrobeats", 8.0}, {"Pop", 4.0}};
    in.taste.recentArtists = {"Burna Boy", "Adele"};
    in.taste.recentTitles = {"Last Last Burna Boy", "Hello Adele", "Rush Ayra Starr"};
    return in;
}

const SectionPlan* find(const std::vector<SectionPlan>& plans, const std::string& id) {
    for (const SectionPlan& p : plans) if (p.id == id) return &p;
    return nullptr;
}

}  // namespace

TEST(DiscoverPlannerTest, AListenerWithHistoryGetsPersonalShelves) {
    const auto plans = planDiscover(withHistory(1));
    for (const char* id : {"mixes", "recents", "recommended", "more-like", "recent-based", "albums", "popular-artists", "popular-songs", "release-radar", "discover-new"}) {
        EXPECT_NE(find(plans, id), nullptr) << id;
    }
    EXPECT_EQ(find(plans, "more-like")->title, "More like Burna Boy");
    EXPECT_EQ(find(plans, "mixes")->kind, "mixes");
    EXPECT_LE(find(plans, "mixes")->queries.size(), 4u);
    EXPECT_GE(std::count_if(plans.begin(), plans.end(), [](const SectionPlan& p) { return p.id.rfind("genre-", 0) == 0; }), 2);
}

TEST(DiscoverPlannerTest, ANewListenerStillGetsAFullScreenButNoPersonalShelves) {
    PlannerInput in;
    in.seed = 5;
    const auto plans = planDiscover(in);
    EXPECT_EQ(find(plans, "mixes"), nullptr);
    EXPECT_EQ(find(plans, "recents"), nullptr);
    EXPECT_EQ(find(plans, "more-like"), nullptr);
    EXPECT_NE(find(plans, "recommended"), nullptr);
    EXPECT_NE(find(plans, "popular-songs"), nullptr);
    EXPECT_NE(find(plans, "discover-new"), nullptr);
    EXPECT_GE(plans.size(), 6u);
}

TEST(DiscoverPlannerTest, EveryShelfHasAUniqueIdAndSomethingToAskFor) {
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        const auto plans = planDiscover(withHistory(seed));
        std::set<std::string> ids;
        for (const SectionPlan& p : plans) {
            EXPECT_TRUE(ids.insert(p.id).second) << "duplicate id " << p.id;
            EXPECT_FALSE(p.title.empty());
            if (p.kind != "recents") EXPECT_FALSE(p.queries.empty()) << p.id;
        }
    }
}

TEST(DiscoverPlannerTest, TheSameSeedPlansTheSameScreen) {
    const auto a = planDiscover(withHistory(42));
    const auto b = planDiscover(withHistory(42));
    ASSERT_EQ(a.size(), b.size());
    for (std::size_t i = 0; i < a.size(); ++i) EXPECT_EQ(a[i].queries, b[i].queries);
}

TEST(DiscoverPlannerTest, EveryRefreshAsksForDifferentThings) {
    std::set<std::string> firstQueries;
    for (std::uint64_t seed = 1; seed <= 12; ++seed) {
        const auto plans = planDiscover(withHistory(seed));
        std::string signature;
        for (const SectionPlan& p : plans) for (const std::string& q : p.queries) signature += q + "|";
        firstQueries.insert(signature);
    }
    EXPECT_GE(firstQueries.size(), 10u) << "twelve refreshes should give (nearly) twelve different screens";
}

TEST(DiscoverPlannerTest, WhatWasShownRecentlyIsNotAskedForAgainWhileThereIsAChoice) {
    PlannerInput in = withHistory(3);
    const auto first = planDiscover(in);
    std::set<std::string> shownGenres;
    for (const SectionPlan& p : first) if (p.id.rfind("genre-", 0) == 0 || p.id == "discover-new") shownGenres.insert(p.tag);
    in.seed = 4;
    in.avoid = shownGenres;
    const auto second = planDiscover(in);
    for (const SectionPlan& p : second) {
        if (p.id == "discover-new") EXPECT_EQ(shownGenres.count(p.tag), 0u) << "'" << p.tag << "' was just shown";
    }
}

TEST(DiscoverPlannerTest, SomethingNewIsFarFromWhatIsUsuallyPlayed) {
    for (std::uint64_t seed = 1; seed <= 30; ++seed) {
        const auto plans = planDiscover(withHistory(seed));
        const SectionPlan* fresh = find(plans, "discover-new");
        ASSERT_NE(fresh, nullptr);
        EXPECT_NE(fresh->tag, "Afrobeats");
        EXPECT_NE(fresh->tag, "Pop");
        EXPECT_FALSE(fresh->tag.empty());
    }
}

TEST(DiscoverPlannerTest, TheReleaseRadarNamesTheMonth) {
    const auto plans = planDiscover(withHistory(1));
    const SectionPlan* radar = find(plans, "release-radar");
    ASSERT_NE(radar, nullptr);
    const bool named = std::any_of(radar->queries.begin(), radar->queries.end(), [](const std::string& q) { return q.find("October 2026") != std::string::npos; });
    EXPECT_TRUE(named);
    EXPECT_STREQ(monthName(13), "");
    EXPECT_STREQ(monthName(1), "January");
}

TEST(DiscoverPlannerTest, LongListensAndGeneratedPlaylistsHaveTheirOwnShelves) {
    const auto plans = planDiscover(withHistory(17));
    const SectionPlan* longListens = find(plans, "long-listens");
    const SectionPlan* playlists = find(plans, "generated-playlists");
    ASSERT_NE(longListens, nullptr);
    ASSERT_NE(playlists, nullptr);
    EXPECT_EQ(longListens->title, "Long listens");
    EXPECT_EQ(playlists->kind, "playlists");
    EXPECT_FALSE(longListens->queries.empty());
    EXPECT_FALSE(playlists->queries.empty());
}

TEST(DiscoverPlannerTest, TheTopMixesComeFromTheTopArtists) {
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        const auto plans = planDiscover(withHistory(seed));
        const SectionPlan* mixes = find(plans, "mixes");
        ASSERT_NE(mixes, nullptr);
        std::set<std::string> unique(mixes->queries.begin(), mixes->queries.end());
        EXPECT_EQ(unique.size(), mixes->queries.size()) << "no artist twice in one refresh";
        for (const std::string& q : mixes->queries) {
            EXPECT_TRUE(q == "Burna Boy" || q == "Adele" || q == "Drake" || q == "Sauti Sol" || q == "Rihanna") << q;
        }
    }
}
