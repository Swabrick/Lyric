// Taste controls: what is left out of suggestions, snoozes that end, and the history that can be forgotten.

#include "json_min.hpp"
#include "library_rpc.hpp"

#include <gtest/gtest.h>

#include <set>
#include <string>

using lyric::core::LibraryDatabase;
using lyric::core::LibraryTrack;
using lyric_mobile::libraryCall;
using lyric_mobile::parseJson;

namespace {

void add(LibraryDatabase& db, const std::string& path, const std::string& title, const std::string& artist,
         const std::string& album, int plays = 0) {
    LibraryTrack t;
    t.path = path;
    t.title = title;
    t.artist = artist;
    t.album = album;
    t.albumArtist = artist;
    t.durationSeconds = 180;
    db.upsertTrack(t);
    for (int i = 0; i < plays; ++i) db.recordPlay(path);
}

std::set<std::string> pathsOf(const std::string& answer, const char* shelf) {
    std::set<std::string> out;
    const auto j = parseJson(answer);
    for (const auto& t : j->find(shelf)->array) out.insert(t.str("path"));
    return out;
}

struct Fixture {
    Fixture() : db(":memory:") {
        add(db, "/m/a1.mp3", "A one", "Band A", "Album A", 5);
        add(db, "/m/a2.mp3", "A two", "Band A", "Album A", 4);
        add(db, "/m/b1.mp3", "B one", "Band B", "Album B1", 3);
        add(db, "/m/b2.mp3", "B two", "Band B", "Album B2", 2);
        add(db, "/m/c1.mp3", "C one", "Band C", "Album C", 1);
    }
    std::string call(const std::string& r) { return libraryCall(db, r); }
    LibraryDatabase db;
};

}  // namespace

TEST(TasteTest, AnExcludedSongLeavesSuggestionsButStaysInTheLibraryAndLikes) {
    Fixture f;
    f.call(R"({"op":"like","path":"/m/a1.mp3","liked":true})");
    EXPECT_NE(f.call(R"({"op":"taste_exclude","kind":"song","path":"/m/a1.mp3","mode":"exclude"})").find("\"ok\":true"), std::string::npos);
    const std::string home = f.call(R"({"op":"home"})");
    EXPECT_EQ(pathsOf(home, "mostPlayed").count("/m/a1.mp3"), 0u);
    EXPECT_EQ(pathsOf(home, "random").count("/m/a1.mp3"), 0u);
    EXPECT_EQ(pathsOf(f.call(R"({"op":"liked"})"), "tracks").count("/m/a1.mp3"), 1u);  // likes unaffected
    EXPECT_EQ(pathsOf(f.call(R"({"op":"songs","limit":20})"), "tracks").count("/m/a1.mp3"), 1u);
    EXPECT_EQ(pathsOf(home, "recentlyAdded").count("/m/a1.mp3"), 1u);  // a record, not a suggestion
}

TEST(TasteTest, AnExcludedArtistTakesAllItsSongsOutOfSuggestions) {
    Fixture f;
    f.call(R"({"op":"taste_exclude","kind":"artist","artist":"Band A"})");
    const auto most = pathsOf(f.call(R"({"op":"home"})"), "mostPlayed");
    EXPECT_EQ(most.count("/m/a1.mp3"), 0u);
    EXPECT_EQ(most.count("/m/a2.mp3"), 0u);
    EXPECT_EQ(most.count("/m/b1.mp3"), 1u);
}

TEST(TasteTest, AnExcludedAlbumTakesOnlyThatAlbumOut) {
    Fixture f;
    f.call(R"({"op":"taste_exclude","kind":"album","album":"Album B1","artist":"Band B"})");
    const auto most = pathsOf(f.call(R"({"op":"home"})"), "mostPlayed");
    EXPECT_EQ(most.count("/m/b1.mp3"), 0u);
    EXPECT_EQ(most.count("/m/b2.mp3"), 1u);
}

TEST(TasteTest, ASnoozeEndsByItself) {
    Fixture f;
    f.call(R"({"op":"taste_exclude","kind":"song","path":"/m/a1.mp3","mode":"snooze","days":30,"now":1000})");
    EXPECT_EQ(pathsOf(f.call(R"({"op":"home","now":1000})"), "mostPlayed").count("/m/a1.mp3"), 0u);
    EXPECT_EQ(pathsOf(f.call(R"({"op":"home","now":1000)" R"(})"), "mostPlayed").count("/m/a1.mp3"), 0u);
    const long later = 1000 + 31L * 86400;
    EXPECT_EQ(pathsOf(f.call("{\"op\":\"home\",\"now\":" + std::to_string(later) + "}"), "mostPlayed").count("/m/a1.mp3"), 1u);
    const auto list = parseJson(f.call("{\"op\":\"taste_list\",\"now\":" + std::to_string(later) + "}"));
    EXPECT_TRUE(list->find("exclusions")->array.empty());  // the ended snooze is gone from the list too
}

TEST(TasteTest, TheListNamesWhatWasExcluded) {
    Fixture f;
    f.call(R"({"op":"taste_exclude","kind":"song","path":"/m/b1.mp3","mode":"not_interested"})");
    f.call(R"({"op":"taste_exclude","kind":"album","album":"Album C","artist":"Band C"})");
    f.call(R"({"op":"taste_exclude","kind":"artist","artist":"Band A","mode":"exclude"})");
    const auto list = parseJson(f.call(R"({"op":"taste_list"})"));
    ASSERT_TRUE(list.has_value());
    const auto& items = list->find("exclusions")->array;
    ASSERT_EQ(items.size(), 3u);
    std::set<std::string> titles;
    for (const auto& e : items) titles.insert(e.str("kind") + ":" + e.str("title"));
    EXPECT_EQ(titles.count("song:B one"), 1u);
    EXPECT_EQ(titles.count("album:Album C"), 1u);
    EXPECT_EQ(titles.count("artist:Band A"), 1u);
}

TEST(TasteTest, IncludeAgainBringsTheSongBack) {
    Fixture f;
    f.call(R"({"op":"taste_exclude","kind":"artist","artist":"Band A"})");
    f.call(R"({"op":"taste_include","kind":"artist","subject":"Band A"})");
    EXPECT_EQ(pathsOf(f.call(R"({"op":"home"})"), "mostPlayed").count("/m/a1.mp3"), 1u);
}

TEST(TasteTest, AnExclusionFollowsASongThatMovedBecauseItUsesTheRowNotThePath) {
    Fixture f;
    f.call(R"({"op":"taste_exclude","kind":"song","path":"/m/a1.mp3"})");
    const auto id = f.db.track("/m/a1.mp3")->id;
    ASSERT_TRUE(f.db.movePath(id, "/elsewhere/a1.mp3"));
    EXPECT_EQ(pathsOf(f.call(R"({"op":"home"})"), "mostPlayed").count("/elsewhere/a1.mp3"), 0u);
}

TEST(TasteTest, BadRequestsAreRefused) {
    Fixture f;
    EXPECT_NE(f.call(R"({"op":"taste_exclude","kind":"song","path":"/nope.mp3"})").find("\"ok\":false"), std::string::npos);
    EXPECT_NE(f.call(R"({"op":"taste_exclude","kind":"planet","artist":"x"})").find("\"ok\":false"), std::string::npos);
    EXPECT_NE(f.call(R"({"op":"taste_exclude","kind":"artist","artist":"x","mode":"banish"})").find("\"ok\":false"), std::string::npos);
}

TEST(TasteTest, ClearingTheHistoryForgetsPlaysButKeepsEverythingElse) {
    Fixture f;
    f.call(R"({"op":"like","path":"/m/a1.mp3","liked":true})");
    ASSERT_GT(f.db.track("/m/a1.mp3")->playCount, 0);
    EXPECT_NE(f.call(R"({"op":"clear_history"})").find("\"ok\":true"), std::string::npos);
    EXPECT_EQ(f.db.track("/m/a1.mp3")->playCount, 0);
    EXPECT_EQ(f.db.track("/m/a1.mp3")->lastPlayedAt, 0);
    EXPECT_TRUE(f.db.track("/m/a1.mp3")->liked);
    EXPECT_TRUE(pathsOf(f.call(R"({"op":"home"})"), "recentlyPlayed").empty());
}
