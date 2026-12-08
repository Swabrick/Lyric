// Plain data for the screens, read from the core's JSON answers. No Flutter imports: this file is unit-tested
// with the Dart SDK alone.

/// Android reports a missing tag as the text "<unknown>".
String _clean(Object? value) {
  final text = value is String ? value : '';
  return text == '<unknown>' ? '' : text;
}

int _int(Object? value) => value is num ? value.toInt() : 0;

class Track {
  const Track({
    required this.id,
    required this.path,
    required this.title,
    required this.artist,
    required this.album,
    required this.albumArtist,
    this.genre = '',
    this.year = 0,
    this.trackNumber = 0,
    this.durationMs = 0,
    this.playCount = 0,
    this.liked = false,
    this.available = true,
  });

  factory Track.fromJson(Map<String, Object?> j) {
    final path = j['path'] is String ? j['path']! as String : '';
    final title = _clean(j['title']);
    return Track(
      id: _int(j['id']),
      path: path,
      title: title.isNotEmpty ? title : fileStem(path),
      artist: _clean(j['artist']),
      album: _clean(j['album']),
      albumArtist: _clean(j['albumArtist']),
      genre: _clean(j['genre']),
      year: _int(j['year']),
      trackNumber: _int(j['trackNumber']),
      durationMs: _int(j['durationMs']),
      playCount: _int(j['playCount']),
      liked: j['liked'] == true,
      available: j['available'] != false,
    );
  }

  final int id;
  final String path;
  final String title;
  final String artist;
  final String album;
  final String albumArtist;
  final String genre;
  final int year;
  final int trackNumber;
  final int durationMs;
  final int playCount;
  final bool liked;

  /// False when the last scan did not find the file ("Not on this device"). The song stays in lists and playlists.
  final bool available;

  String get displayArtist => artist.isEmpty ? 'Unknown artist' : artist;
  String get displayAlbum => album.isEmpty ? 'Unknown album' : album;

  /// The artist an album is filed under (the album artist, or the track artist when untagged).
  String get albumOwner => albumArtist.isNotEmpty ? albumArtist : artist;

  /// One key per album: every song of an album shares one artwork (and one cache entry).
  String get artKey => album.isEmpty ? 'file:$path' : 'album:$albumOwner\u001f$album';

  Map<String, Object?> toJson() => {
        'id': id,
        'path': path,
        'title': title,
        'artist': artist,
        'album': album,
        'albumArtist': albumArtist,
        'genre': genre,
        'year': year,
        'trackNumber': trackNumber,
        'durationMs': durationMs,
        'playCount': playCount,
        'liked': liked,
        'available': available,
      };

  Track copyWith({bool? liked}) => Track(
        id: id,
        path: path,
        title: title,
        artist: artist,
        album: album,
        albumArtist: albumArtist,
        genre: genre,
        year: year,
        trackNumber: trackNumber,
        durationMs: durationMs,
        playCount: playCount,
        liked: liked ?? this.liked,
        available: available,
      );
}

String fileStem(String path) {
  final slash = path.lastIndexOf('/');
  var name = slash >= 0 ? path.substring(slash + 1) : path;
  final dot = name.lastIndexOf('.');
  if (dot > 0) name = name.substring(0, dot);
  return name;
}

class Album {
  const Album({
    required this.album,
    required this.artist,
    required this.year,
    required this.trackCount,
    required this.coverPath,
  });

  factory Album.fromJson(Map<String, Object?> j) => Album(
        album: _clean(j['album']),
        artist: _clean(j['artist']),
        year: _int(j['year']),
        trackCount: _int(j['trackCount']),
        coverPath: j['coverPath'] is String ? j['coverPath']! as String : '',
      );

  final String album;
  final String artist;
  final int year;
  final int trackCount;
  final String coverPath;

  String get displayAlbum => album.isEmpty ? 'Unknown album' : album;
  String get displayArtist => artist.isEmpty ? 'Unknown artist' : artist;
  String get artKey => album.isEmpty ? 'file:$coverPath' : 'album:$artist\u001f$album';
}

class Artist {
  const Artist({
    required this.name,
    required this.trackCount,
    required this.albumCount,
    required this.coverPath,
  });

  factory Artist.fromJson(Map<String, Object?> j) => Artist(
        name: _clean(j['name']),
        trackCount: _int(j['trackCount']),
        albumCount: _int(j['albumCount']),
        coverPath: j['coverPath'] is String ? j['coverPath']! as String : '',
      );

  final String name;
  final int trackCount;
  final int albumCount;
  final String coverPath;

  String get displayName => name.isEmpty ? 'Unknown artist' : name;
  String get artKey => 'artist:$name';
}

class Playlist {
  const Playlist({
    required this.id,
    required this.name,
    required this.trackCount,
    required this.coverPath,
  });

  factory Playlist.fromJson(Map<String, Object?> j) => Playlist(
        id: _int(j['id']),
        name: j['name'] is String ? j['name']! as String : '',
        trackCount: _int(j['trackCount']),
        coverPath: j['coverPath'] is String ? j['coverPath']! as String : '',
      );

  final int id;
  final String name;
  final int trackCount;
  final String coverPath;

  String get artKey => 'playlist:$id';
}

/// What the player shows: the audible song, where it is, and the queue's switches.
class PlayerSnapshot {
  const PlayerSnapshot({
    this.track,
    this.state = 0,
    this.positionMs = 0,
    this.durationMs = 0,
    this.shuffle = false,
    this.repeat = 0,
    this.hasNext = false,
    this.hasPrevious = false,
    this.restored = false,
    this.contextKey = '',
  });

  /// The song, or null when nothing is playing and nothing is remembered.
  final Track? track;

  /// 0 idle, 1 playing, 2 paused, 3 finished, 4 error (values of lyric_get_state).
  final int state;
  final int positionMs;
  final int durationMs;
  final bool shuffle;

  /// 0 off, 1 all, 2 one.
  final int repeat;
  final bool hasNext;
  final bool hasPrevious;

  /// The song is only remembered from the last run: the engine is idle and pressing play starts it again.
  final bool restored;

  /// The key of the list being played ("library", "album:...", ...), "" when unknown.
  final String contextKey;

  bool get isPlaying => state == 1;
  bool get hasTrack => track != null;
  double get progress => durationMs <= 0 ? 0 : (positionMs / durationMs).clamp(0.0, 1.0);

  @override
  bool operator ==(Object other) =>
      other is PlayerSnapshot &&
      other.track?.path == track?.path &&
      other.track?.liked == track?.liked &&
      other.state == state &&
      other.positionMs == positionMs &&
      other.durationMs == durationMs &&
      other.shuffle == shuffle &&
      other.repeat == repeat &&
      other.hasNext == hasNext &&
      other.hasPrevious == hasPrevious &&
      other.restored == restored &&
      other.contextKey == contextKey;

  @override
  int get hashCode => Object.hash(track?.path, track?.liked, state, positionMs, durationMs, shuffle, repeat,
      hasNext, hasPrevious, restored, contextKey);
}

/// The key the core files a list under (its shuffle memory too). A screen compares it with the playing list's key
/// to know "is this the list that is playing?". Must match `resolveContext` in lyric_c.cpp.
String contextKeyOf(Map<String, Object?> request) => switch (request['kind']) {
      'library' => 'library',
      'album' => 'album:${request['artist']}\u001f${request['album']}',
      'artist' => 'artist:${request['artist']}',
      'playlist' => 'playlist:${request['id']}',
      'liked' => 'liked',
      'paths' => 'list',
      _ => '',
    };

/// "3:56", "1:02:09".
String formatClock(int ms) {
  final total = ms < 0 ? 0 : ms ~/ 1000;
  final h = total ~/ 3600;
  final m = (total % 3600) ~/ 60;
  final s = total % 60;
  final ss = s.toString().padLeft(2, '0');
  return h > 0 ? '$h:${m.toString().padLeft(2, '0')}:$ss' : '$m:$ss';
}

/// "28 songs", "1 song".
String songCount(int n) => n == 1 ? '1 song' : '$n songs';

/// "1h 42m" or "42 min".
String formatTotal(int ms) {
  final minutes = ms ~/ 60000;
  if (minutes >= 60) return '${minutes ~/ 60}h ${(minutes % 60).toString().padLeft(2, '0')}m';
  return '$minutes min';
}
