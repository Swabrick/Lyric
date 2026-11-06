#include "Lyric/core/DiscoverPlanner.hpp"

#include "Lyric/core/MoodClassifier.hpp"

#include <algorithm>
#include <array>
#include <random>

namespace lyric::core {

namespace {

class Chooser {
public:
    Chooser(std::uint64_t seed, const std::set<std::string>& avoid) : rng_(seed), avoid_(avoid) {}

    /// A random element, preferring ones not in the avoid set; the choice is remembered so one refresh never repeats itself.
    template <class T>
    const T* pick(const std::vector<T>& options, const std::string& (*name)(const T&)) {
        std::vector<const T*> fresh;
        std::vector<const T*> any;
        for (const T& option : options) {
            const std::string& n = name(option);
            if (used_.count(n) != 0) continue;
            any.push_back(&option);
            if (avoid_.count(n) == 0) fresh.push_back(&option);
        }
        const auto& source = fresh.empty() ? any : fresh;
        if (source.empty()) return nullptr;
        const T* chosen = source[std::uniform_int_distribution<std::size_t>(0, source.size() - 1)(rng_)];
        used_.insert(name(*chosen));
        return chosen;
    }

    std::string pickString(const std::vector<std::string>& options) {
        const std::string* p = pick<std::string>(options, [](const std::string& s) -> const std::string& { return s; });
        return p ? *p : std::string();
    }

    std::size_t below(std::size_t n) { return n == 0 ? 0 : std::uniform_int_distribution<std::size_t>(0, n - 1)(rng_); }
    bool avoided(const std::string& s) const { return avoid_.count(s) != 0; }
    void markUsed(const std::string& s) { used_.insert(s); }

private:
    std::mt19937_64 rng_;
    const std::set<std::string>& avoid_;
    std::set<std::string> used_;
};

std::string with(const std::string& a, const std::string& b) { return a + " " + b; }

std::vector<std::string> shuffled(std::vector<std::string> v, Chooser& c) {
    // A simple Fisher-Yates driven by the chooser so the order changes with the seed.
    for (std::size_t i = v.size(); i > 1; --i) std::swap(v[i - 1], v[c.below(i)]);
    return v;
}

}  // namespace

const char* monthName(int month) {
    static const std::array<const char*, 12> names{{"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"}};
    return month >= 1 && month <= 12 ? names[static_cast<std::size_t>(month - 1)] : "";
}

std::vector<SectionPlan> planDiscover(const PlannerInput& in) {
    Chooser c(in.seed, in.avoid);
    const std::string year = std::to_string(in.year);
    const TasteSummary& taste = in.taste;
    std::vector<SectionPlan> plans;

    // ---- the genres: those the listener plays, then the rest of the world's ----
    std::size_t known = 0;
    const std::string* all = knownGenres(&known);
    std::vector<std::string> liked;
    for (const Scored& g : taste.genres) liked.push_back(g.name);
    std::vector<std::string> notLiked;
    for (std::size_t i = 0; i < known; ++i) {
        if (std::find(liked.begin(), liked.end(), all[i]) == liked.end()) notLiked.push_back(all[i]);
    }

    // ---- personal shelves ----
    if (taste.hasHistory()) {
        // Your top mixes: the artists played most (a random few of the top ones, so a refresh shows other mixes too).
        std::vector<std::string> top;
        for (std::size_t i = 0; i < taste.artists.size() && i < 8; ++i) top.push_back(taste.artists[i].name);
        SectionPlan mixes;
        mixes.id = "mixes";
        mixes.title = "Your top mixes";
        mixes.subtitle = "Made from what you listen to";
        mixes.kind = "mixes";
        mixes.maxItems = 4;
        for (int i = 0; i < 4; ++i) {
            const std::string artist = c.pickString(top);
            if (artist.empty()) break;
            mixes.queries.push_back(artist);
        }
        if (!mixes.queries.empty()) plans.push_back(std::move(mixes));

        SectionPlan recents;
        recents.id = "recents";
        recents.title = "Recents";
        recents.kind = "recents";
        recents.maxItems = 12;
        plans.push_back(std::move(recents));

        // Recommended for today: the genres and artists you like, with fresh wording each time.
        {
            SectionPlan p;
            p.id = "recommended";
            p.title = "Recommended for today";
            p.subtitle = "Picked from your taste";
            p.kind = "songs";
            const std::vector<std::string> flavours{"new songs", "best songs", "hits", "essentials", "popular songs", "deep cuts"};
            for (int i = 0; i < 3; ++i) {
                const std::string seed = (i == 1 && !liked.empty()) ? c.pickString(liked) : c.pickString(top);
                if (seed.empty()) continue;
                p.queries.push_back(with(seed, c.pickString(flavours)));
            }
            if (!p.queries.empty()) plans.push_back(std::move(p));
        }

        // More like: artists near the one played most.
        {
            const std::string anchor = taste.artists.front().name;
            SectionPlan p;
            p.id = "more-like";
            p.title = "More like " + anchor;
            p.subtitle = "Artists you might like";
            p.kind = "artists";
            p.tag = anchor;
            p.maxItems = 12;
            p.queries = {"artists similar to " + anchor, anchor + " fans also like", "artists like " + anchor};
            plans.push_back(std::move(p));
        }

        // Based on your recent listening: what is close to the last songs.
        if (!taste.recentTitles.empty()) {
            SectionPlan p;
            p.id = "recent-based";
            p.title = "Based on your recent listening";
            p.kind = "songs";
            const std::size_t limit = std::min<std::size_t>(taste.recentTitles.size(), 5);
            std::vector<std::string> options(taste.recentTitles.begin(), taste.recentTitles.begin() + static_cast<std::ptrdiff_t>(limit));
            for (int i = 0; i < 2; ++i) {
                const std::string t = c.pickString(options);
                if (!t.empty()) p.queries.push_back("songs like " + t);
            }
            if (!p.queries.empty()) plans.push_back(std::move(p));
        }
    } else {
        SectionPlan p;
        p.id = "recommended";
        p.title = "Recommended for today";
        p.subtitle = "A start; it gets better as you listen";
        p.kind = "songs";
        p.queries = shuffled({"top songs today", "best new songs " + year, "most played songs this week"}, c);
        plans.push_back(std::move(p));
    }

    // ---- genres: two or three, the listener's first, then one that is somewhat new ----
    {
        std::vector<std::string> picks;
        const std::size_t wanted = 3;
        std::vector<std::string> pool = liked.empty() ? notLiked : liked;
        for (std::size_t i = 0; i < wanted && !pool.empty(); ++i) {
            std::string g = c.pickString(pool);
            if (!g.empty()) picks.push_back(g);
        }
        if (picks.size() < wanted) {
            for (const std::string& g : notLiked) {
                if (picks.size() >= wanted) break;
                if (std::find(picks.begin(), picks.end(), g) == picks.end() && !c.avoided(g)) picks.push_back(g);
            }
        }
        const std::vector<std::string> wordings{" hits", " music", " essentials", " new songs", " best songs"};
        int n = 0;
        for (const std::string& g : picks) {
            SectionPlan p;
            p.id = "genre-" + std::to_string(++n);
            p.title = g;
            p.subtitle = std::find(liked.begin(), liked.end(), g) != liked.end() ? "Because you listen to it" : "Worth a listen";
            p.kind = "songs";
            p.tag = g;
            p.queries = {g + c.pickString(wordings), g + " " + year};
            plans.push_back(std::move(p));
            c.markUsed(g);
        }
        // Mark the genres of this refresh so the next planner call can avoid them via PlannerInput::avoid.
    }

    // ---- albums ----
    {
        SectionPlan p;
        p.id = "albums";
        p.title = "Albums picked for you";
        p.kind = "albums";
        p.maxItems = 12;
        const std::string g = !liked.empty() ? c.pickString(liked) : c.pickString(notLiked);
        p.tag = g;
        p.queries = {g + " best albums", g + " albums " + year};
        if (taste.hasHistory()) p.queries.insert(p.queries.begin(), taste.artists[c.below(std::min<std::size_t>(taste.artists.size(), 4))].name + " albums");
        plans.push_back(std::move(p));
    }

    // ---- what is popular ----
    {
        SectionPlan p;
        p.id = "popular-artists";
        p.title = "Popular artists";
        p.kind = "artists";
        p.maxItems = 12;
        p.queries = shuffled({"popular artists " + year, "top artists right now", "biggest artists this year"}, c);
        plans.push_back(std::move(p));
    }
    {
        SectionPlan p;
        p.id = "popular-songs";
        p.title = "Popular songs";
        p.kind = "songs";
        p.queries = shuffled({"top songs this week", "most popular songs " + year, "trending songs now"}, c);
        plans.push_back(std::move(p));
    }
    {
        SectionPlan p;
        p.id = "release-radar";
        p.title = "Release radar";
        p.subtitle = "New music";
        p.kind = "songs";
        p.queries = {std::string("new music ") + monthName(in.month) + " " + year, "new releases this week", "new songs " + year};
        if (taste.hasHistory()) p.queries.insert(p.queries.begin(), taste.artists[c.below(std::min<std::size_t>(taste.artists.size(), 3))].name + " new song " + year);
        plans.push_back(std::move(p));
    }

    // ---- generated playlists: real playlist collections, distinct from song singles ----
    {
        SectionPlan p;
        p.id = "generated-playlists";
        p.title = "Playlists picked for you";
        p.subtitle = "Curated collections to start a mood or a moment";
        p.kind = "playlists";
        p.maxItems = 12;
        const std::string genre = !liked.empty() ? c.pickString(liked) : c.pickString(notLiked);
        p.tag = genre;
        p.queries = {genre + " best playlists", genre + " curated playlist", "editorial music playlists " + year};
        plans.push_back(std::move(p));
    }

    // ---- long listens: intentionally separate mixes, live sets and extended sessions ----
    {
        SectionPlan p;
        p.id = "long-listens";
        p.title = "Long listens";
        p.subtitle = "Extended mixes, live sets and uninterrupted sessions";
        p.kind = "songs";
        p.maxItems = 10;
        const std::vector<std::string> styles{"extended DJ mixes", "full live sets", "long afrobeats mixes", "deep house sessions", "instrumental study sessions", "full concert performances"};
        p.queries = {c.pickString(styles) + " full", c.pickString(styles) + " 1 hour"};
        plans.push_back(std::move(p));
    }

    // ---- something completely different ----
    {
        SectionPlan p;
        p.id = "discover-new";
        p.title = "Discover something new";
        p.subtitle = "Far from what you usually play";
        p.kind = "songs";
        std::vector<std::string> options = notLiked.empty() ? std::vector<std::string>(all, all + known) : notLiked;
        // Not any genre already shown in a genre shelf of this refresh.
        std::vector<std::string> unused;
        for (const std::string& g : options) {
            const bool shown = std::any_of(plans.begin(), plans.end(), [&](const SectionPlan& s) { return s.tag == g; });
            if (!shown) unused.push_back(g);
        }
        const std::string g = c.pickString(unused.empty() ? options : unused);
        p.tag = g;
        p.queries = {g + " essentials", g + " music " + year};
        plans.push_back(std::move(p));
    }
    return plans;
}

} // namespace lyric::core
