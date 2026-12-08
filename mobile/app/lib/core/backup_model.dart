import 'dart:convert';
import 'dart:io';

import 'engine_api.dart';
import 'library_api.dart';

class BackupException implements Exception {
  const BackupException(this.message);
  final String message;

  @override
  String toString() => message;
}

/// What a backup file holds.
class BackupSummary {
  const BackupSummary({required this.songs, required this.playlists, required this.liked, required this.createdAt});
  final int songs;
  final int playlists;
  final int liked;

  /// Seconds since 1970; 0 when unknown.
  final int createdAt;

  DateTime? get created => createdAt > 0 ? DateTime.fromMillisecondsSinceEpoch(createdAt * 1000) : null;
}

class BackupEntry {
  const BackupEntry({required this.path, required this.name, required this.bytes, required this.modified});
  final String path;
  final String name;
  final int bytes;
  final DateTime modified;
}

String two(int n) => n.toString().padLeft(2, '0');

/// "lyric-2026-12-06-1530.lyricbackup"
String backupFileName(DateTime when, {String prefix = 'lyric'}) =>
    '$prefix-${when.year}-${two(when.month)}-${two(when.day)}-${two(when.hour)}${two(when.minute)}.lyricbackup';

/// "3.4 MB", "820 KB".
String formatBytes(int bytes) {
  if (bytes >= 1024 * 1024) return '${(bytes / (1024 * 1024)).toStringAsFixed(1)} MB';
  if (bytes >= 1024) return '${(bytes / 1024).round()} KB';
  return '$bytes B';
}

/// Backups of the library and the sound settings, kept in one folder on the phone. The files carry a checksum,
/// so a damaged one is refused before anything is changed. Audio is never part of a backup.
class BackupService {
  BackupService(
    this._engine,
    this._library, {
    required this.directory,
    this.soundFile,
    this.onSoundRestored,
  });

  final EngineApi _engine;
  final LibraryApi _library;

  /// Where the backups live (a folder the user can reach with a file manager or a USB cable).
  final String directory;

  /// The sound settings file, saved inside every backup.
  final String? soundFile;

  /// Called with the sound settings text found in a restored backup.
  final Future<void> Function(String soundJson)? onSoundRestored;

  Map<String, Object?> _call(Map<String, Object?> request) {
    final answer = _engine.backupCall(request);
    if (answer['ok'] != true) {
      final error = answer['error'];
      throw BackupException(error is String && error.isNotEmpty ? error : 'The backup could not be done');
    }
    return answer;
  }

  /// Newest first.
  Future<List<BackupEntry>> list() async {
    final dir = Directory(directory);
    if (!await dir.exists()) return const [];
    final out = <BackupEntry>[];
    await for (final entity in dir.list()) {
      if (entity is File && entity.path.endsWith('.lyricbackup')) {
        final stat = await entity.stat();
        out.add(BackupEntry(
          path: entity.path,
          name: entity.uri.pathSegments.last,
          bytes: stat.size,
          modified: stat.modified,
        ));
      }
    }
    out.sort((a, b) => b.modified.compareTo(a.modified));
    return out;
  }

  Future<BackupSummary> create({String prefix = 'lyric'}) async {
    await Directory(directory).create(recursive: true);
    final path = '$directory/${backupFileName(DateTime.now(), prefix: prefix)}';
    final extras = <String, Object?>{};
    final sound = soundFile;
    if (sound != null && await File(sound).exists()) {
      extras['sound.json'] = await File(sound).readAsString();
    }
    final answer = _call({'op': 'create', 'path': path, 'extras': extras});
    return BackupSummary(
      songs: (answer['songs'] as num?)?.toInt() ?? 0,
      playlists: (answer['playlists'] as num?)?.toInt() ?? 0,
      liked: 0,
      createdAt: DateTime.now().millisecondsSinceEpoch ~/ 1000,
    );
  }

  Future<BackupSummary> inspect(String path) async {
    final a = _call({'op': 'inspect', 'path': path});
    return BackupSummary(
      songs: (a['songs'] as num?)?.toInt() ?? 0,
      playlists: (a['playlists'] as num?)?.toInt() ?? 0,
      liked: (a['liked'] as num?)?.toInt() ?? 0,
      createdAt: (a['createdAt'] as num?)?.toInt() ?? 0,
    );
  }

  /// Replaces the library with the backup's. The library as it is now is saved first ("before-restore"), so a
  /// restore can itself be undone. A damaged backup is refused and nothing changes.
  Future<BackupSummary> restore(String path) async {
    await inspect(path); // refuses a damaged file before anything is touched
    await create(prefix: 'lyric-before-restore');
    final a = _call({'op': 'restore', 'path': path});
    final extras = a['extras'];
    if (extras is Map && extras['sound.json'] is String) {
      final text = extras['sound.json']! as String;
      try {
        jsonDecode(text);
        await onSoundRestored?.call(text);
      } catch (_) {
        // The sound settings of that backup were unreadable: the library is restored, the sound stays as it is.
      }
    }
    _library.announceChange();
    return BackupSummary(
      songs: (a['songs'] as num?)?.toInt() ?? 0,
      playlists: (a['playlists'] as num?)?.toInt() ?? 0,
      liked: 0,
      createdAt: 0,
    );
  }

  Future<void> delete(String path) async {
    final file = File(path);
    if (await file.exists()) await file.delete();
  }
}
