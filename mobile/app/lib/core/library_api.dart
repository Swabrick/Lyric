import 'dart:async';

import 'engine_api.dart';
import 'models.dart';
import 'taste_model.dart';

/// The core refused a request (an unknown song, an empty playlist name, ...). [message] is fit to show.
class LibraryException implements Exception {
  const LibraryException(this.message);
  final String message;

  @override
  String toString() => message;
}

class SongPage {
  const SongPage(this.total, this.tracks);
  final int total;
  final List<Track> tracks;
}

class LibraryCounts {
  const LibraryCounts({
    required this.songs,
    required this.albums,
    required this.artists,
    required this.playlists,
    required this.liked,
    this.unavailable = 0,
  });
  final int songs;
  final int albums;
  final int artists;
  final int playlists;
  final int liked;

  /// Songs the last scan did not find (they are kept, dimmed, until the files come back).
  final int unavailable;
}

class PlaylistList {
  const PlaylistList(this.likedCount, this.playlists);
  final int likedCount;
  final List<Playlist> playlists;
}

class HomeShelves {
  const HomeShelves({
    required this.recentlyAdded,
    required this.recentlyPlayed,
    required this.mostPlayed,
    required this.random,
  });
  final List<Track> recentlyAdded;
  final List<Track> recentlyPlayed;
  final List<Track> mostPlayed;
  final List<Track> random;

  bool get isEmpty => recentlyAdded.isEmpty && random.isEmpty;
}

class SearchResults {
  const SearchResults({
    required this.tracks,
    required this.albums,
    required this.artists,
    required this.playlists,
  });
  final List<Track> tracks;
  final List<Album> albums;
  final List<Artist> artists;
  final List<Playlist> playlists;

  bool get isEmpty => tracks.isEmpty && albums.isEmpty && artists.isEmpty && playlists.isEmpty;
}

/// The library as the screens use it: typed answers over the core's JSON interface. Every change (a like, a
/// playlist edit) is announced on [changes] so lists on screen can reload.
class LibraryApi {
  LibraryApi(this._engine);

  final EngineApi _engine;
  final StreamController<void> _changes = StreamController<void>.broadcast();

  Stream<void> get changes => _changes.stream;

  /// Tells every listening screen that library data changed (also used after a scan).
  void announceChange() {
    if (!_changes.isClosed) _changes.add(null);
  }

  void dispose() {
    _changes.close();
  }

  Map<String, Object?> _call(Map<String, Object?> request) {
    final answer = _engine.libCall(request);
    if (answer['ok'] != true) {
      final error = answer['error'];
      throw LibraryException(error is String && error.isNotEmpty ? error : 'The library could not do that');
    }
    return answer;
  }

  static List<Map<String, Object?>> _rows(Object? value) => value is List
      ? value.map((e) => (e as Map).cast<String, Object?>()).toList()
      : const <Map<String, Object?>>[];

  static List<Track> _tracks(Object? value) => _rows(value).map(Track.fromJson).toList();

  // ---- reading ----

  LibraryCounts counts() {
    final a = _call({'op': 'counts'});
    int n(String k) => (a[k] as num?)?.toInt() ?? 0;
    return LibraryCounts(
      songs: n('songs'),
      albums: n('albums'),
      artists: n('artists'),
      playlists: n('playlists'),
      liked: n('liked'),
      unavailable: n('unavailable'),
    );
  }

  /// [sort]: 'title' (A to Z), 'default' (artist, album, track number) or 'recent' (newest first).
  SongPage songs({int offset = 0, int limit = 200, String sort = 'title'}) {
    final a = _call({'op': 'songs', 'offset': offset, 'limit': limit, 'sort': sort});
    return SongPage((a['total'] as num?)?.toInt() ?? 0, _tracks(a['tracks']));
  }

  /// Where each first letter starts in the A to Z song list (for the letter strip): letter and row.
  List<(String, int)> songIndex() {
    final a = _call({'op': 'song_index'});
    return _rows(a['letters']).map((e) => (e['letter'] as String? ?? '#', (e['offset'] as num?)?.toInt() ?? 0)).toList();
  }

  List<Album> albums() => _rows(_call({'op': 'albums'})['albums']).map(Album.fromJson).toList();

  List<Artist> artists() => _rows(_call({'op': 'artists'})['artists']).map(Artist.fromJson).toList();

  PlaylistList playlists() {
    final a = _call({'op': 'playlists'});
    return PlaylistList(
      (a['likedCount'] as num?)?.toInt() ?? 0,
      _rows(a['playlists']).map(Playlist.fromJson).toList(),
    );
  }

  List<Track> albumTracks(String album, String artist) =>
      _tracks(_call({'op': 'album_tracks', 'album': album, 'artist': artist})['tracks']);

  List<Track> artistTracks(String artist) => _tracks(_call({'op': 'artist_tracks', 'artist': artist})['tracks']);

  List<Track> playlistTracks(int id) => _tracks(_call({'op': 'playlist_tracks', 'id': id})['tracks']);

  List<Track> liked() => _tracks(_call({'op': 'liked'})['tracks']);

  HomeShelves home() {
    final a = _call({'op': 'home'});
    return HomeShelves(
      recentlyAdded: _tracks(a['recentlyAdded']),
      recentlyPlayed: _tracks(a['recentlyPlayed']),
      mostPlayed: _tracks(a['mostPlayed']),
      random: _tracks(a['random']),
    );
  }

  SearchResults search(String query) {
    final a = _call({'op': 'search', 'q': query});
    return SearchResults(
      tracks: _tracks(a['tracks']),
      albums: _rows(a['albums']).map(Album.fromJson).toList(),
      artists: _rows(a['artists']).map(Artist.fromJson).toList(),
      playlists: _rows(a['playlists']).map(Playlist.fromJson).toList(),
    );
  }

  List<String> recentSearches({int limit = 10}) {
    final a = _call({'op': 'recent_searches', 'limit': limit});
    final list = a['searches'];
    return list is List ? list.whereType<String>().toList() : const <String>[];
  }

  void recordSearch(String query) {
    if (query.trim().isEmpty) return;
    _call({'op': 'record_search', 'q': query.trim()});
  }

  void clearSearches() => _call({'op': 'clear_searches'});

  /// The ids of the playlists that already contain this song.
  Set<int> playlistsContaining(String path) {
    final a = _call({'op': 'playlist_membership', 'path': path});
    final ids = a['ids'];
    return ids is List ? ids.whereType<num>().map((n) => n.toInt()).toSet() : <int>{};
  }

  // ---- taste controls ----

  /// Leaves a song, an album or an artist out of suggestions. [mode]: 'exclude', 'snooze' (for [days]) or
  /// 'not_interested'. Likes, playlists and the library itself are not touched.
  void excludeFromTaste({required String kind, String path = '', String album = '', String artist = '', String mode = 'exclude', int days = 30}) {
    _call({'op': 'taste_exclude', 'kind': kind, 'path': path, 'album': album, 'artist': artist, 'mode': mode, 'days': days});
    announceChange();
  }

  List<TasteItem> tasteExclusions() =>
      _rows(_call({'op': 'taste_list'})['exclusions']).map(TasteItem.fromJson).toList();

  void includeAgain(TasteItem item) {
    _call({'op': 'taste_include', 'kind': item.kind, 'subject': item.subject});
    announceChange();
  }

  /// Forgets what was learned from listening (play counts, "recently played"). Likes and playlists stay.
  void clearListeningHistory() {
    _call({'op': 'clear_history'});
    announceChange();
  }

  // ---- changing ----

  void setLiked(String path, bool liked) {
    _call({'op': 'like', 'path': path, 'liked': liked});
    announceChange();
  }

  /// Creates a playlist and returns its id.
  int createPlaylist(String name) {
    final a = _call({'op': 'playlist_create', 'name': name});
    announceChange();
    return (a['id'] as num?)?.toInt() ?? 0;
  }

  void renamePlaylist(int id, String name) {
    _call({'op': 'playlist_rename', 'id': id, 'name': name});
    announceChange();
  }

  void deletePlaylist(int id) {
    _call({'op': 'playlist_delete', 'id': id});
    announceChange();
  }

  /// Adds songs to the end of a playlist; songs already in it are skipped. Returns how many were added.
  int addToPlaylist(int id, List<String> paths) {
    final a = _call({'op': 'playlist_add', 'id': id, 'paths': paths});
    announceChange();
    return (a['added'] as num?)?.toInt() ?? 0;
  }

  /// Puts a playlist's songs in this order (the paths must be exactly the songs it has).
  void reorderPlaylist(int id, List<String> paths) {
    _call({'op': 'playlist_reorder', 'id': id, 'paths': paths});
    announceChange();
  }

  void removeFromPlaylist(int id, String path) {
    _call({'op': 'playlist_remove', 'id': id, 'path': path});
    announceChange();
  }
}
