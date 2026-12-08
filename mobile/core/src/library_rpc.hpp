#pragma once

// The library as the app sees it: one JSON request in, one JSON answer out. A single entry point keeps the C
// interface small however many screens the UI grows; every operation is a thin wrapper over LibraryDatabase.
//
// Request: {"op":"songs","offset":0,"limit":200,"sort":"title"}. Answer: {"ok":true,...} or
// {"ok":false,"error":"..."}. See libraryCall for the list of operations.

#include "Lyric/core/LibraryDatabase.hpp"
#include "Lyric/core/Lyrics.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lyric_mobile {

/// One song as a JSON object: {id, path, title, artist, album, albumArtist, genre, year, trackNumber, durationMs,
/// playCount, liked}.
void appendTrackJson(std::string& out, const lyric::core::LibraryTrack& track);

/// Lyrics as JSON: {"ok":true,"found":bool,"synced":bool,"source":"tags"|"file"|"none","lines":[{"t":ms,"text":".."}]}.
/// `t` is -1 for lines of lyrics that are not time-synced.
std::string lyricsJson(const std::optional<lyric::core::Lyrics>& lyrics, const std::string& source);

/// Sorts songs A to Z by title (capitals ignored), then by artist: the order of the Songs list. The same function
/// orders a library context played from that list, so Next goes to the song shown below the one that was tapped.
void sortTracksByTitle(std::vector<lyric::core::LibraryTrack>& tracks);

/// The song with this path as JSON, or a stand-in titled with the file name when it is not in the library.
std::string trackJsonForPath(const lyric::core::LibraryDatabase& db, const std::string& path);

/// Queries:
///   counts                                   -> songs, albums, artists, playlists, liked
///   songs {offset, limit, sort}              -> total, offset, tracks   (sort: title | default | recent)
///   albums | artists | playlists             -> albums [{album, artist, year, trackCount, coverPath}], ...
///   song_index                               -> letters [{letter, offset}] of the A to Z list ("#" for non-letters)
///   album_tracks {album, artist} | artist_tracks {artist} | playlist_tracks {id} | liked
///                                            -> tracks
///   home                                     -> recentlyAdded, recentlyPlayed, mostPlayed, random
///   search {q}                               -> tracks, albums, artists, playlists
///   recent_searches {limit} | record_search {q} | clear_searches
///   playlist_membership {path}               -> ids of the playlists that contain the song
/// Changes:
///   taste_exclude {kind: song|album|artist, path | album+artist | artist, mode: exclude|snooze|not_interested, days}
///   taste_include {kind, subject} | taste_list -> exclusions [{kind, subject, mode, until, title, subtitle}]
///   clear_history                           (play counts and last-played times go back to zero)
///   like {path, liked}
///   playlist_create {name} -> id | playlist_rename {id, name} | playlist_delete {id}
///   playlist_add {id, paths[]} -> added, skipped | playlist_remove {id, path}
///   playlist_reorder {id, paths[]}   (paths must be exactly the playlist's songs, in the new order)
std::string libraryCall(lyric::core::LibraryDatabase& db, const std::string& requestJson);

}  // namespace lyric_mobile
