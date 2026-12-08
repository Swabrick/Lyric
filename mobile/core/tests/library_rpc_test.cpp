// Tests of the JSON reader and of the library's JSON interface, over a real (in-memory) LibraryDatabase.

#include "json_min.hpp"
#include "library_rpc.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

using lyric::core::LibraryDatabase;
using lyric::core::LibraryTrack;
using lyric_mobile::Json;
using lyric_mobile::jsonQuote;
using lyric_mobile::libraryCall;
using lyric_mobile::parseJson;

namespace {

LibraryTrack song(const std::string& path, const std::string& title, const std::string& artist,
                  const std::string& album, int trackNo, double seconds = 200.0) {
    LibraryTrack t;
    t.path = path;
    t.title = title;
    t.artist = artist;
    t.album = album;
    t.albumArtist = artist;
    t.trackNumber = trackNo;
    t.durationSeconds = seconds;
    t.addedAt = 1000 + trackNo;
    return t;
}

struct Fixture {
    Fixture() : db(":memory:") {
        db.upsertTrack(song("/m/currents-1.mp3", "Let It Happen", "Tame Impala", "Currents", 1));
        db.upsertTrack(song("/m/currents-2.mp3", "Borderline", "Tame Impala", "Currents", 2));
        db.upsertTrack(song("/m/currents-3.mp3", "The Less I Know The Better", "Tame Impala", "Currents", 3));
        db.upsertTrack(song("/m/after-1.mp3", "Snooze", "SZA", "SOS", 1));
        db.upsertTrack(song("/m/after-2.mp3", "Blinding Lights", "The Weeknd", "After Hours", 1));
        db.upsertTrack(song("/m/beyonce.mp3", "Halo", "Beyonc\xC3\xA9", "I Am", 1));
    }
    std::string call(const std::string& request) { return libraryCall(db, request); }
    LibraryDatabase db;
};

bool contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

}  // namespace

// ------------------------------------------------------------------ JSON reader

TEST(JsonMinTest, ReadsAFlatRequest) {
    const auto j = parseJson(R"({"op":"songs","offset":40,"limit":200,"flag":true,"paths":["/a","/b"]})");
    ASSERT_TRUE(j.has_value());
    EXPECT_EQ(j->str("op"), "songs");
    EXPECT_EQ(j->integer("offset"), 40);
    EXPECT_EQ(j->integer("missing", 7), 7);
    EXPECT_TRUE(j->flag("flag"));
    EXPECT_EQ(j->strings("paths"), (std::vector<std::string>{"/a", "/b"}));
}

TEST(JsonMinTest, DecodesEscapesAndSurrogatePairs) {
    const auto j = parseJson(R"({"s":"line\nbreak \"q\" \\ \u00e9 \ud83c\udfb5"})");
    ASSERT_TRUE(j.has_value());
    EXPECT_EQ(j->str("s"), "line\nbreak \"q\" \\ \xC3\xA9 \xF0\x9F\x8E\xB5");
}

TEST(JsonMinTest, RejectsWhatItDoesNotUnderstand) {
    for (const char* bad : {"", "{", "{\"a\":}", "{\"a\":1,}", "[1,2", "{\"a\":\"\\x\"}", "{\"a\":1} extra",
                            "{\"a\":\"\\ud83c\"}", "nul"}) {
        EXPECT_FALSE(parseJson(bad).has_value()) << bad;
    }
}

TEST(JsonMinTest, DeepNestingIsRefusedNotCrashed) {
    EXPECT_FALSE(parseJson(std::string(500, '[') + std::string(500, ']')).has_value());
}

TEST(JsonMinTest, QuotedStringsReadBackTheSame) {
    const std::string original = "tab\t \"quote\" back\\slash \x01 caf\xC3\xA9";
    std::string quoted;
    jsonQuote(quoted, original);
    const auto j = parseJson("{\"s\":" + quoted + "}");
    ASSERT_TRUE(j.has_value());
    EXPECT_EQ(j->str("s"), original);
}

// ------------------------------------------------------------------ queries

TEST(LibraryRpcTest, CountsEverything) {
    Fixture f;
    const std::string out = f.call(R"({"op":"counts"})");
    EXPECT_TRUE(contains(out, "\"ok\":true"));
    EXPECT_TRUE(contains(out, "\"songs\":6"));
    EXPECT_TRUE(contains(out, "\"albums\":4"));
    EXPECT_TRUE(contains(out, "\"artists\":4"));
    EXPECT_TRUE(contains(out, "\"liked\":0"));
}

TEST(LibraryRpcTest, SongsAreSortedByTitleByDefaultAndPaged) {
    Fixture f;
    const std::string all = f.call(R"({"op":"songs","limit":10})");
    const auto pos = [&](const char* t) { return all.find(t); };
    EXPECT_LT(pos("Blinding Lights"), pos("Borderline"));
    EXPECT_LT(pos("Borderline"), pos("Halo"));
    EXPECT_LT(pos("Halo"), pos("Let It Happen"));
    EXPECT_LT(pos("Let It Happen"), pos("Snooze"));
    EXPECT_LT(pos("Snooze"), pos("The Less I Know The Better"));

    const std::string page = f.call(R"({"op":"songs","offset":4,"limit":10})");
    EXPECT_TRUE(contains(page, "Snooze"));
    EXPECT_FALSE(contains(page, "Blinding Lights"));
    EXPECT_TRUE(contains(page, "\"total\":6"));

    EXPECT_TRUE(contains(f.call(R"({"op":"songs","offset":99,"limit":10})"), "\"tracks\":[]"));
}

TEST(LibraryRpcTest, SongsCanBeInLibraryOrderOrNewestFirst) {
    Fixture f;
    const std::string def = f.call(R"({"op":"songs","sort":"default","limit":10})");
    EXPECT_LT(def.find("Beyonc"), def.find("Snooze"));  // artist order
    const std::string recent = f.call(R"({"op":"songs","sort":"recent","limit":2})");
    EXPECT_TRUE(contains(recent, "The Less I Know The Better") || contains(recent, "Halo") || contains(recent, "Snooze"));
}

TEST(LibraryRpcTest, AlbumAndArtistViews) {
    Fixture f;
    const std::string album = f.call(R"({"op":"album_tracks","album":"Currents","artist":"Tame Impala"})");
    EXPECT_TRUE(contains(album, "Let It Happen"));
    EXPECT_TRUE(contains(album, "Borderline"));
    EXPECT_FALSE(contains(album, "Snooze"));
    EXPECT_TRUE(contains(f.call(R"({"op":"artist_tracks","artist":"SZA"})"), "Snooze"));
    const std::string albums = f.call(R"({"op":"albums"})");
    EXPECT_TRUE(contains(albums, "\"album\":\"Currents\""));
    EXPECT_TRUE(contains(albums, "\"trackCount\":3"));
    EXPECT_TRUE(contains(f.call(R"({"op":"artists"})"), "\"name\":\"Tame Impala\""));
}

TEST(LibraryRpcTest, LikesAppearInTheLikedListAndTheSongs) {
    Fixture f;
    EXPECT_TRUE(contains(f.call(R"({"op":"liked"})"), "\"tracks\":[]"));
    EXPECT_TRUE(contains(f.call(R"({"op":"like","path":"/m/after-1.mp3","liked":true})"), "\"ok\":true"));
    EXPECT_TRUE(contains(f.call(R"({"op":"liked"})"), "Snooze"));
    EXPECT_TRUE(contains(f.call(R"({"op":"songs","limit":10})"), "\"liked\":true"));
    EXPECT_TRUE(contains(f.call(R"({"op":"counts"})"), "\"liked\":1"));
    f.call(R"({"op":"like","path":"/m/after-1.mp3","liked":false})");
    EXPECT_TRUE(contains(f.call(R"({"op":"liked"})"), "\"tracks\":[]"));
}

TEST(LibraryRpcTest, LikingAnUnknownSongIsAnError) {
    Fixture f;
    EXPECT_TRUE(contains(f.call(R"({"op":"like","path":"/nope.mp3","liked":true})"), "\"ok\":false"));
}

TEST(LibraryRpcTest, SearchFindsSongsArtistsAlbumsAndPlaylists) {
    Fixture f;
    f.call(R"({"op":"playlist_create","name":"Tame Sunday"})");
    const std::string out = f.call(R"({"op":"search","q":"tame"})");
    EXPECT_TRUE(contains(out, "Borderline"));
    EXPECT_TRUE(contains(out, "\"name\":\"Tame Impala\""));
    EXPECT_TRUE(contains(out, "Tame Sunday"));
    EXPECT_TRUE(contains(f.call(R"({"op":"search","q":"beyonce"})"), "Halo"));  // accents ignored
    EXPECT_TRUE(contains(f.call(R"({"op":"search","q":"zzzz"})"), "\"tracks\":[]"));
}

TEST(LibraryRpcTest, SearchHistoryRoundTrip) {
    Fixture f;
    f.call(R"({"op":"record_search","q":"tame"})");
    f.call(R"({"op":"record_search","q":"sza"})");
    const std::string recents = f.call(R"({"op":"recent_searches","limit":5})");
    EXPECT_TRUE(contains(recents, "\"sza\""));
    EXPECT_TRUE(contains(recents, "\"tame\""));
    f.call(R"({"op":"clear_searches"})");
    EXPECT_TRUE(contains(f.call(R"({"op":"recent_searches"})"), "\"searches\":[]"));
}

TEST(LibraryRpcTest, HomeHasItsShelves) {
    Fixture f;
    const std::string out = f.call(R"({"op":"home"})");
    for (const char* key : {"recentlyAdded", "recentlyPlayed", "mostPlayed", "random"}) EXPECT_TRUE(contains(out, key)) << key;
}

// ------------------------------------------------------------------ playlists

TEST(LibraryRpcTest, PlaylistLifecycle) {
    Fixture f;
    const std::string created = f.call(R"({"op":"playlist_create","name":"Afterhours"})");
    ASSERT_TRUE(contains(created, "\"ok\":true"));
    const auto id = parseJson(created)->integer("id");
    ASSERT_GT(id, 0);
    const std::string idText = std::to_string(id);

    const std::string added = f.call("{\"op\":\"playlist_add\",\"id\":" + idText +
                                     ",\"paths\":[\"/m/after-1.mp3\",\"/m/after-2.mp3\",\"/m/after-1.mp3\"]}");
    EXPECT_TRUE(contains(added, "\"added\":2"));
    EXPECT_TRUE(contains(added, "\"skipped\":1"));  // the repeat

    const std::string tracks = f.call("{\"op\":\"playlist_tracks\",\"id\":" + idText + "}");
    EXPECT_LT(tracks.find("Snooze"), tracks.find("Blinding Lights"));  // kept in the order added

    EXPECT_TRUE(contains(f.call(R"({"op":"playlists"})"), "\"trackCount\":2"));
    EXPECT_TRUE(contains(f.call("{\"op\":\"playlist_membership\",\"path\":\"/m/after-1.mp3\"}"), "\"ids\":[" + idText + "]"));
    EXPECT_TRUE(contains(f.call("{\"op\":\"playlist_membership\",\"path\":\"/m/beyonce.mp3\"}"), "\"ids\":[]"));

    EXPECT_TRUE(contains(f.call("{\"op\":\"playlist_rename\",\"id\":" + idText + ",\"name\":\"Late Drive\"}"), "\"ok\":true"));
    EXPECT_TRUE(contains(f.call(R"({"op":"playlists"})"), "Late Drive"));

    EXPECT_TRUE(contains(f.call("{\"op\":\"playlist_remove\",\"id\":" + idText + ",\"path\":\"/m/after-1.mp3\"}"), "\"ok\":true"));
    EXPECT_FALSE(contains(f.call("{\"op\":\"playlist_tracks\",\"id\":" + idText + "}"), "Snooze"));

    EXPECT_TRUE(contains(f.call("{\"op\":\"playlist_delete\",\"id\":" + idText + "}"), "\"ok\":true"));
    EXPECT_TRUE(contains(f.call(R"({"op":"playlists"})"), "\"playlists\":[]"));
    EXPECT_TRUE(contains(f.call("{\"op\":\"playlist_delete\",\"id\":" + idText + "}"), "\"ok\":false"));
}

TEST(LibraryRpcTest, APlaylistNeedsAName) {
    Fixture f;
    EXPECT_TRUE(contains(f.call(R"({"op":"playlist_create","name":"   "})"), "\"ok\":false"));
    EXPECT_TRUE(contains(f.call(R"({"op":"playlist_create"})"), "\"ok\":false"));
}

// ------------------------------------------------------------------ bad requests

TEST(LibraryRpcTest, BadRequestsGetAnErrorNotACrash) {
    Fixture f;
    EXPECT_TRUE(contains(f.call("not json"), "\"ok\":false"));
    EXPECT_TRUE(contains(f.call("[1,2]"), "\"ok\":false"));
    EXPECT_TRUE(contains(f.call(R"({"op":"fly"})"), "unknown operation: fly"));
    EXPECT_TRUE(contains(f.call(R"({"limit":5})"), "\"ok\":false"));
}

TEST(LibraryRpcTest, TitlesWithQuotesAndNewlinesStayValidJson) {
    Fixture f;
    f.db.upsertTrack(song("/m/odd.mp3", "Say \"Hello\"\nWorld \\ \xE2\x80\x94 caf\xC3\xA9", "A", "B", 1));
    const auto j = parseJson(f.call(R"({"op":"songs","limit":50})"));
    ASSERT_TRUE(j.has_value());
    bool found = false;
    for (const auto& t : j->find("tracks")->array) {
        if (t.str("path") == "/m/odd.mp3") {
            found = true;
            EXPECT_EQ(t.str("title"), "Say \"Hello\"\nWorld \\ \xE2\x80\x94 caf\xC3\xA9");
        }
    }
    EXPECT_TRUE(found);
}
