import 'dart:async';
import 'dart:convert';
import 'dart:io';

/// The small choices the user makes in the interface, kept in one file (`ui_prefs.json`): which playlists are
/// pinned, whether "Liked songs" is pinned, whether Lyric may look for music on the phone, the profile name.
///
/// Pure Dart (no Flutter), so the logic is checked without a phone. Reads are instant (everything is in memory);
/// every change is written at once, through a temporary file and a rename, so a crash never leaves half a file.
class UiPrefs {
  UiPrefs(this.file) {
    _load();
  }

  /// A store that is never written (for tests that do not care about disk).
  UiPrefs.memory() : file = null;

  final String? file;
  final StreamController<void> _changes = StreamController<void>.broadcast();

  final Set<int> _pinned = <int>{};
  bool _likedPinned = true;
  bool? _localMusic;
  bool _welcomeSeen = false;
  String _userName = '';
  bool _wifiOnly = true;
  bool _autoDownloadOnWifi = false;
  bool _motionCover = true;
  bool _notifyScan = true;

  /// Fires after every change.
  Stream<void> get changes => _changes.stream;

  // ------------------------------------------------------------ pins

  /// Pinned playlist ids, in the order they were pinned.
  List<int> get pinnedPlaylists => List<int>.unmodifiable(_pinned);

  bool isPinned(int playlistId) => _pinned.contains(playlistId);

  void setPinned(int playlistId, bool pinned) {
    final changed = pinned ? _pinned.add(playlistId) : _pinned.remove(playlistId);
    if (changed) _commit();
  }

  /// Playlists that were deleted must not stay pinned: keep only the ids that still exist.
  void forgetMissingPlaylists(Iterable<int> existing) {
    final keep = existing.toSet();
    final before = _pinned.length;
    _pinned.removeWhere((id) => !keep.contains(id));
    if (_pinned.length != before) _commit();
  }

  /// "Liked songs" is pinned at the top of the playlists by default; the user can unpin it.
  bool get likedPinned => _likedPinned;

  set likedPinned(bool value) {
    if (value == _likedPinned) return;
    _likedPinned = value;
    _commit();
  }

  // ------------------------------------------------------------ local music (an opt-in made in Settings)

  /// Whether the user asked Lyric to look for music on this phone. `null` until the app decides or the user does.
  bool? get localMusic => _localMusic;

  set localMusic(bool? value) {
    if (value == _localMusic) return;
    _localMusic = value;
    _commit();
  }

  /// A phone that already has songs in Lyric's library from before this setting existed counts as opted in, so
  /// nobody loses their music. Returns the answer in force.
  bool resolveLocalMusic({required int songsInLibrary}) {
    if (_localMusic == null && songsInLibrary > 0) {
      _localMusic = true;
      _commit();
    }
    return _localMusic ?? false;
  }

  // ------------------------------------------------------------ the rest

  bool get welcomeSeen => _welcomeSeen;

  set welcomeSeen(bool value) {
    if (value == _welcomeSeen) return;
    _welcomeSeen = value;
    _commit();
  }

  String get userName => _userName;

  set userName(String value) {
    final clean = value.trim();
    if (clean == _userName) return;
    _userName = clean.length > 40 ? clean.substring(0, 40) : clean;
    _commit();
  }

  bool get wifiOnlyDownloads => _wifiOnly;

  set wifiOnlyDownloads(bool value) {
    if (value == _wifiOnly) return;
    _wifiOnly = value;
    _commit();
  }

  bool get autoDownloadOnWifi => _autoDownloadOnWifi;

  set autoDownloadOnWifi(bool value) {
    if (value == _autoDownloadOnWifi) return;
    _autoDownloadOnWifi = value;
    _commit();
  }

  bool get motionCover => _motionCover;

  set motionCover(bool value) {
    if (value == _motionCover) return;
    _motionCover = value;
    _commit();
  }

  bool get notifyScan => _notifyScan;

  set notifyScan(bool value) {
    if (value == _notifyScan) return;
    _notifyScan = value;
    _commit();
  }

  // ------------------------------------------------------------ disk

  void _load() {
    final path = file;
    if (path == null) return;
    try {
      final f = File(path);
      if (!f.existsSync()) return;
      final decoded = jsonDecode(f.readAsStringSync());
      if (decoded is! Map) return;
      final pins = decoded['pinned'];
      if (pins is List) {
        for (final p in pins) {
          if (p is num) _pinned.add(p.toInt());
        }
      }
      if (decoded['likedPinned'] is bool) _likedPinned = decoded['likedPinned'] as bool;
      if (decoded['localMusic'] is bool) _localMusic = decoded['localMusic'] as bool;
      if (decoded['welcomeSeen'] is bool) _welcomeSeen = decoded['welcomeSeen'] as bool;
      if (decoded['userName'] is String) _userName = decoded['userName'] as String;
      if (decoded['wifiOnly'] is bool) _wifiOnly = decoded['wifiOnly'] as bool;
      if (decoded['autoDownload'] is bool) _autoDownloadOnWifi = decoded['autoDownload'] as bool;
      if (decoded['motionCover'] is bool) _motionCover = decoded['motionCover'] as bool;
      if (decoded['notifyScan'] is bool) _notifyScan = decoded['notifyScan'] as bool;
    } catch (_) {
      // A damaged file is the same as no file: the defaults apply and the next change rewrites it.
    }
  }

  void _commit() {
    _write();
    if (!_changes.isClosed) _changes.add(null);
  }

  void _write() {
    final path = file;
    if (path == null) return;
    try {
      final tmp = File('$path.tmp');
      tmp.writeAsStringSync(
        jsonEncode({
          'pinned': _pinned.toList(),
          'likedPinned': _likedPinned,
          if (_localMusic != null) 'localMusic': _localMusic,
          'welcomeSeen': _welcomeSeen,
          'userName': _userName,
          'wifiOnly': _wifiOnly,
          'autoDownload': _autoDownloadOnWifi,
          'motionCover': _motionCover,
          'notifyScan': _notifyScan,
        }),
        flush: true,
      );
      tmp.renameSync(path);
    } catch (_) {
      // Not being able to save a preference must never break the screen that changed it.
    }
  }

  void dispose() => _changes.close();
}

/// The order of the rows in Library > Playlists: pinned first ("Liked songs" leading when it is pinned), then the
/// others, with "New playlist" always the very last row. Pure and checked in `tool/core_checks.dart`.
///
/// Returns a list of row tokens: `liked`, `p<id>` and `new`.
List<String> playlistRowOrder({
  required List<int> playlistIds,
  required Set<int> pinned,
  required bool likedPinned,
}) {
  final pinnedIds = playlistIds.where(pinned.contains).toList();
  final restIds = playlistIds.where((id) => !pinned.contains(id)).toList();
  return [
    if (likedPinned) 'liked',
    for (final id in pinnedIds) 'p$id',
    if (!likedPinned) 'liked',
    for (final id in restIds) 'p$id',
    'new',
  ];
}
