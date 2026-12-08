#include "library_rpc.hpp"

#include "json_min.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <ctime>
#include <set>

namespace lyric_mobile {

namespace {

using lyric::core::LibraryAlbum;
using lyric::core::LibraryArtist;
using lyric::core::LibraryDatabase;
using lyric::core::LibraryPlaylist;
using lyric::core::LibraryTrack;

std::string fileStem(const std::string& path) {
    const std::size_t slash = path.find_last_of('/');
    std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    const std::size_t dot = name.find_last_of('.');
    if (dot != std::string::npos && dot > 0) name.resize(dot);
    return name;
}

std::string lowered(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));  // ASCII only: UTF-8 bytes pass
    return s;
}

std::string fail(const std::string& message) {
    std::string out = "{\"ok\":false,\"error\":";
    jsonQuote(out, message);
    return out + "}";
}

void field(std::string& out, const char* name, const std::string& value) {
    out += '"';
    out += name;
    out += "\":";
    jsonQuote(out, value);
}

// What the user asked Lyric to leave out of suggestions, ready to test a song against.
class TasteFilter {
public:
    TasteFilter(LibraryDatabase& db, std::int64_t now) {
        for (const auto& e : db.tasteExclusions(now)) {
            if (e.kind == "song") songs_.insert(std::strtoll(e.subject.c_str(), nullptr, 10));
            else if (e.kind == "album") albums_.insert(e.subject);
            else if (e.kind == "artist") artists_.insert(e.subject);
        }
    }
    bool excluded(const LibraryTrack& t) const {
        if (songs_.count(t.id) != 0) return true;
        const std::string owner = t.albumArtist.empty() ? t.artist : t.albumArtist;
        if (!t.album.empty() && albums_.count(owner + '\x1f' + t.album) != 0) return true;
        return !t.artist.empty() && artists_.count(t.artist) != 0;
    }
    std::vector<LibraryTrack> apply(std::vector<LibraryTrack> tracks) const {
        tracks.erase(std::remove_if(tracks.begin(), tracks.end(), [this](const LibraryTrack& t) { return excluded(t); }),
                     tracks.end());
        return tracks;
    }

private:
    std::set<std::int64_t> songs_;
    std::set<std::string> albums_;
    std::set<std::string> artists_;
};

std::vector<LibraryTrack> onlyAvailable(std::vector<LibraryTrack> tracks) {
    tracks.erase(std::remove_if(tracks.begin(), tracks.end(), [](const LibraryTrack& t) { return !t.available; }),
                 tracks.end());
    return tracks;
}

void tracksArray(std::string& out, const std::vector<LibraryTrack>& tracks) {
    out += '[';
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        if (i > 0) out += ',';
        appendTrackJson(out, tracks[i]);
    }
    out += ']';
}

void albumsArray(std::string& out, const std::vector<LibraryAlbum>& albums) {
    out += '[';
    for (std::size_t i = 0; i < albums.size(); ++i) {
        if (i > 0) out += ',';
        out += '{';
        field(out, "album", albums[i].album);
        out += ',';
        field(out, "artist", albums[i].artist);
        out += ",\"year\":" + std::to_string(albums[i].year);
        out += ",\"trackCount\":" + std::to_string(albums[i].trackCount) + ',';
        field(out, "coverPath", albums[i].coverPath);
        out += '}';
    }
    out += ']';
}

void artistsArray(std::string& out, const std::vector<LibraryArtist>& artists) {
    out += '[';
    for (std::size_t i = 0; i < artists.size(); ++i) {
        if (i > 0) out += ',';
        out += '{';
        field(out, "name", artists[i].name);
        out += ",\"trackCount\":" + std::to_string(artists[i].trackCount);
        out += ",\"albumCount\":" + std::to_string(artists[i].albumCount) + ',';
        field(out, "coverPath", artists[i].coverPath);
        out += '}';
    }
    out += ']';
}

void playlistsArray(std::string& out, const std::vector<LibraryPlaylist>& playlists) {
    out += '[';
    for (std::size_t i = 0; i < playlists.size(); ++i) {
        if (i > 0) out += ',';
        out += "{\"id\":" + std::to_string(playlists[i].id) + ',';
        field(out, "name", playlists[i].name);
        out += ",\"trackCount\":" + std::to_string(playlists[i].trackCount) + ',';
        field(out, "coverPath", playlists[i].coverPath);
        out += '}';
    }
    out += ']';
}

std::string ok(const std::string& body = "") {
    return body.empty() ? "{\"ok\":true}" : "{\"ok\":true," + body + "}";
}

// The song list in the order of the "sort" request.
std::vector<LibraryTrack> sortedSlice(const LibraryDatabase& db, const std::string& sort, int offset, int limit) {
    if (sort == "default") {
        return db.allTracks(limit, offset);
    }
    if (sort == "recent") {
        auto all = db.recentlyAdded(offset + limit);
        if (static_cast<int>(all.size()) <= offset) return {};
        return {all.begin() + offset, all.end()};
    }
    auto all = db.allTracks(1000000, 0);
    sortTracksByTitle(all);
    if (static_cast<int>(all.size()) <= offset) return {};
    const auto first = all.begin() + offset;
    const auto last = first + std::min<std::ptrdiff_t>(limit, all.end() - first);
    return {first, last};
}

}  // namespace

std::string lyricsJson(const std::optional<lyric::core::Lyrics>& lyrics, const std::string& source) {
    std::string out = "{\"ok\":true,\"found\":";
    out += lyrics ? "true" : "false";
    out += std::string(",\"synced\":") + (lyrics && lyrics->synced ? "true" : "false") + ",\"source\":";
    jsonQuote(out, lyrics ? source : "none");
    out += ",\"lines\":[";
    if (lyrics) {
        for (std::size_t i = 0; i < lyrics->lines.size(); ++i) {
            if (i > 0) out += ',';
            const auto& line = lyrics->lines[i];
            const std::int64_t ms = line.timeSeconds < 0 ? -1 : static_cast<std::int64_t>(std::llround(line.timeSeconds * 1000.0));
            out += "{\"t\":" + std::to_string(ms) + ",\"text\":";
            jsonQuote(out, line.text);
            out += '}';
        }
    }
    return out + "]}";
}

void sortTracksByTitle(std::vector<LibraryTrack>& tracks) {
    std::stable_sort(tracks.begin(), tracks.end(), [](const LibraryTrack& a, const LibraryTrack& b) {
        const std::string ta = lowered(a.title.empty() ? fileStem(a.path) : a.title);
        const std::string tb = lowered(b.title.empty() ? fileStem(b.path) : b.title);
        return ta != tb ? ta < tb : lowered(a.artist) < lowered(b.artist);
    });
}

void appendTrackJson(std::string& out, const LibraryTrack& t) {
    out += "{\"id\":" + std::to_string(t.id) + ',';
    field(out, "path", t.path);
    out += ',';
    field(out, "title", t.title.empty() ? fileStem(t.path) : t.title);
    out += ',';
    field(out, "artist", t.artist);
    out += ',';
    field(out, "album", t.album);
    out += ',';
    field(out, "albumArtist", t.albumArtist);
    out += ',';
    field(out, "genre", t.genre);
    out += ",\"year\":" + std::to_string(t.year);
    out += ",\"trackNumber\":" + std::to_string(t.trackNumber);
    out += ",\"durationMs\":" + std::to_string(static_cast<std::int64_t>(t.durationSeconds * 1000.0));
    out += ",\"playCount\":" + std::to_string(t.playCount);
    out += std::string(",\"liked\":") + (t.liked ? "true" : "false");
    out += std::string(",\"available\":") + (t.available ? "true" : "false") + '}';
}

std::string trackJsonForPath(const LibraryDatabase& db, const std::string& path) {
    std::string out;
    if (const auto t = db.track(path)) {
        appendTrackJson(out, *t);
        return out;
    }
    LibraryTrack stand;
    stand.path = path;
    appendTrackJson(out, stand);
    return out;
}

std::string libraryCall(LibraryDatabase& db, const std::string& requestJson) {
    const auto parsed = parseJson(requestJson);
    if (!parsed || parsed->type != Json::Type::Object) {
        return fail("the request is not a JSON object");
    }
    const Json& req = *parsed;
    const std::string op = req.str("op");

    try {
        if (op == "counts") {
            return ok("\"songs\":" + std::to_string(db.trackCount()) + ",\"albums\":" +
                      std::to_string(db.albums().size()) + ",\"artists\":" + std::to_string(db.artists().size()) +
                      ",\"playlists\":" + std::to_string(db.playlists().size()) +
                      ",\"liked\":" + std::to_string(db.likedCount()) +
                      ",\"unavailable\":" + std::to_string(db.unavailableCount()));
        }
        if (op == "songs") {
            const int offset = static_cast<int>(std::max<std::int64_t>(0, req.integer("offset", 0)));
            const int limit = static_cast<int>(std::clamp<std::int64_t>(req.integer("limit", 200), 1, 1000));
            std::string out = "\"total\":" + std::to_string(db.trackCount()) + ",\"offset\":" + std::to_string(offset) +
                              ",\"tracks\":";
            tracksArray(out, sortedSlice(db, req.str("sort", "title"), offset, limit));
            return ok(out);
        }
        if (op == "song_index") {
            // Where each first letter of the A to Z song list starts, for the letter strip at the screen's edge.
            auto all = db.allTracks(1000000, 0);
            sortTracksByTitle(all);
            std::string out = "\"letters\":[";
            std::string last;
            bool first = true;
            for (std::size_t i = 0; i < all.size(); ++i) {
                const std::string title = all[i].title.empty() ? fileStem(all[i].path) : all[i].title;
                std::string letter = "#";
                if (!title.empty()) {
                    const unsigned char c = static_cast<unsigned char>(title[0]);
                    if (std::isalpha(c)) letter = std::string(1, static_cast<char>(std::toupper(c)));
                }
                if (letter != last) {
                    if (!first) out += ',';
                    first = false;
                    out += "{\"letter\":\"" + letter + "\",\"offset\":" + std::to_string(i) + "}";
                    last = letter;
                }
            }
            return ok(out + "]");
        }
        if (op == "albums") {
            std::string out = "\"albums\":";
            albumsArray(out, db.albums());
            return ok(out);
        }
        if (op == "artists") {
            std::string out = "\"artists\":";
            artistsArray(out, db.artists());
            return ok(out);
        }
        if (op == "playlists") {
            std::string out = "\"likedCount\":" + std::to_string(db.likedCount()) + ",\"playlists\":";
            playlistsArray(out, db.playlists());
            return ok(out);
        }
        if (op == "album_tracks" || op == "artist_tracks" || op == "playlist_tracks" || op == "liked") {
            std::vector<LibraryTrack> tracks;
            if (op == "album_tracks") tracks = db.tracksOfAlbum(req.str("album"), req.str("artist"));
            else if (op == "artist_tracks") tracks = db.tracksOfArtist(req.str("artist"));
            else if (op == "playlist_tracks") tracks = db.playlistTracks(req.integer("id"));
            else tracks = db.likedTracks();
            std::string out = "\"tracks\":";
            tracksArray(out, tracks);
            return ok(out);
        }
        if (op == "home") {
            std::string out = "\"recentlyAdded\":";
            // Shelves hold only songs that can be played now. Suggestions (quick picks, most played) leave out what the
            // user excluded; what was added or played is a record, not a suggestion, and stays.
            const TasteFilter taste(db, req.integer("now", static_cast<std::int64_t>(std::time(nullptr))));
            tracksArray(out, onlyAvailable(db.recentlyAdded(24)));
            out += ",\"recentlyPlayed\":";
            tracksArray(out, onlyAvailable(db.recentlyPlayed(24)));
            out += ",\"mostPlayed\":";
            tracksArray(out, taste.apply(onlyAvailable(db.mostPlayed(24))));
            out += ",\"random\":";
            tracksArray(out, taste.apply(onlyAvailable(db.randomTracks(48))));
            return ok(out);
        }
        if (op == "search") {
            const std::string q = req.str("q");
            const auto results = db.search(q, 50, 12);
            std::vector<LibraryPlaylist> matching;
            const std::string needle = lowered(q);
            if (!needle.empty()) {
                for (const auto& p : db.playlists()) {
                    if (lowered(p.name).find(needle) != std::string::npos) matching.push_back(p);
                }
            }
            std::string out = "\"tracks\":";
            tracksArray(out, onlyAvailable(results.tracks));
            out += ",\"albums\":";
            albumsArray(out, results.albums);
            out += ",\"artists\":";
            artistsArray(out, results.artists);
            out += ",\"playlists\":";
            playlistsArray(out, matching);
            return ok(out);
        }
        if (op == "recent_searches") {
            const auto recents = db.recentSearches(static_cast<int>(std::clamp<std::int64_t>(req.integer("limit", 10), 1, 50)));
            std::string out = "\"searches\":[";
            for (std::size_t i = 0; i < recents.size(); ++i) {
                if (i > 0) out += ',';
                jsonQuote(out, recents[i]);
            }
            return ok(out + "]");
        }
        if (op == "record_search") {
            db.recordSearch(req.str("q"));
            return ok();
        }
        if (op == "clear_searches") {
            db.clearSearches();
            return ok();
        }
        if (op == "playlist_membership") {
            const std::string path = req.str("path");
            std::string out = "\"ids\":[";
            bool first = true;
            for (const auto& p : db.playlists()) {
                for (const auto& t : db.playlistTracks(p.id)) {
                    if (t.path == path) {
                        if (!first) out += ',';
                        first = false;
                        out += std::to_string(p.id);
                        break;
                    }
                }
            }
            return ok(out + "]");
        }

        // ---- changes ----
        if (op == "like") {
            const std::string path = req.str("path");
            if (path.empty() || !db.track(path)) return fail("that song is not in the library");
            db.setLiked(path, req.flag("liked", true));
            return ok();
        }
        if (op == "playlist_create") {
            std::string name = req.str("name");
            while (!name.empty() && name.back() == ' ') name.pop_back();
            if (name.empty()) return fail("a playlist needs a name");
            const std::int64_t id = db.createPlaylist(name);
            if (id == 0) return fail("the playlist could not be created");
            return ok("\"id\":" + std::to_string(id));
        }
        if (op == "playlist_rename") {
            std::string name = req.str("name");
            while (!name.empty() && name.back() == ' ') name.pop_back();
            if (name.empty()) return fail("a playlist needs a name");
            return db.renamePlaylist(req.integer("id"), name) ? ok() : fail("that playlist does not exist");
        }
        if (op == "playlist_delete") {
            return db.deletePlaylist(req.integer("id")) ? ok() : fail("that playlist does not exist");
        }
        if (op == "playlist_add") {
            const std::int64_t id = req.integer("id");
            int added = 0, skipped = 0;
            db.beginBatch();
            for (const std::string& path : req.strings("paths")) {
                if (db.addToPlaylist(id, path)) ++added;
                else ++skipped;  // already in it, or not a song of the library
            }
            db.commitBatch();
            return ok("\"added\":" + std::to_string(added) + ",\"skipped\":" + std::to_string(skipped));
        }
        if (op == "taste_exclude") {
            // kind song: {path}; album: {album, artist}; artist: {artist}. mode: exclude | snooze | not_interested.
            const std::string kind = req.str("kind");
            const std::string mode = req.str("mode", "exclude");
            const std::int64_t now = req.integer("now", static_cast<std::int64_t>(std::time(nullptr)));
            std::string subject;
            if (kind == "song") {
                const auto t = db.track(req.str("path"));
                if (!t) return fail("that song is not in the library");
                subject = std::to_string(t->id);
            } else if (kind == "album") {
                subject = req.str("artist") + '\x1f' + req.str("album");
            } else if (kind == "artist") {
                subject = req.str("artist");
            } else {
                return fail("unknown kind: " + kind);
            }
            const std::int64_t until = mode == "snooze" ? now + req.integer("days", 30) * 86400 : 0;
            return db.setTasteExclusion(kind, subject, mode, until, now) ? ok() : fail("that could not be saved");
        }
        if (op == "taste_include") {
            return db.removeTasteExclusion(req.str("kind"), req.str("subject")) ? ok() : fail("that could not be saved");
        }
        if (op == "taste_list") {
            const auto list = db.tasteExclusions(req.integer("now", static_cast<std::int64_t>(std::time(nullptr))));
            std::string out = "\"exclusions\":[";
            for (std::size_t i = 0; i < list.size(); ++i) {
                const auto& e = list[i];
                std::string title = e.subject;
                std::string subtitle;
                if (e.kind == "song") {
                    if (const auto t = db.trackById(std::strtoll(e.subject.c_str(), nullptr, 10))) {
                        title = t->title.empty() ? fileStem(t->path) : t->title;
                        subtitle = t->artist;
                    }
                } else if (e.kind == "album") {
                    const std::size_t split = e.subject.find('\x1f');
                    title = split == std::string::npos ? e.subject : e.subject.substr(split + 1);
                    subtitle = split == std::string::npos ? "" : e.subject.substr(0, split);
                }
                if (i > 0) out += ',';
                out += "{";
                field(out, "kind", e.kind);
                out += ',';
                field(out, "subject", e.subject);
                out += ',';
                field(out, "mode", e.mode);
                out += ",\"until\":" + std::to_string(e.until) + ',';
                field(out, "title", title);
                out += ',';
                field(out, "subtitle", subtitle);
                out += "}";
            }
            return ok(out + "]");
        }
        if (op == "clear_history") {
            return db.clearListeningHistory() ? ok() : fail("that could not be done");
        }
        if (op == "playlist_reorder") {
            return db.reorderPlaylist(req.integer("id"), req.strings("paths")) ? ok()
                                                                                : fail("the playlist's songs do not match that order");
        }
        if (op == "playlist_remove") {
            return db.removeFromPlaylist(req.integer("id"), req.str("path")) ? ok() : fail("that song is not in the playlist");
        }
    } catch (const std::exception& ex) {
        return fail(ex.what());
    } catch (...) {
        return fail("unknown error");
    }
    return fail("unknown operation: " + op);
}

}  // namespace lyric_mobile
