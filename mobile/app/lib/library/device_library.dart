import 'package:flutter/services.dart';

const _channel = MethodChannel('com.booker.lyric/playback');

/// The answer to "may Lyric read the phone's music?".
enum AudioAccess {
  granted,

  /// Not asked yet, or refused once. The system dialog can still appear.
  denied,

  /// Refused for good. Only the app settings can change it.
  blocked;

  static AudioAccess parse(String? value) => switch (value) {
        'granted' => AudioAccess.granted,
        'blocked' => AudioAccess.blocked,
        _ => AudioAccess.denied,
      };
}

/// One row from the phone's media index (first version: plain data for a test screen).
class DeviceSong {
  const DeviceSong({
    required this.id,
    required this.title,
    required this.artist,
    required this.album,
    required this.durationMs,
    required this.path,
    required this.sizeBytes,
    required this.modifiedSeconds,
  });

  factory DeviceSong.fromMap(Map<Object?, Object?> m) {
    final path = (m['path'] as String?) ?? '';
    final rawTitle = (m['title'] as String?) ?? '';
    return DeviceSong(
      id: (m['id'] as int?) ?? 0,
      title: rawTitle.isNotEmpty ? rawTitle : _fileName(path),
      artist: (m['artist'] as String?) ?? '',
      album: (m['album'] as String?) ?? '',
      durationMs: (m['durationMs'] as int?) ?? 0,
      path: path,
      sizeBytes: (m['sizeBytes'] as int?) ?? 0,
      modifiedSeconds: (m['modifiedSeconds'] as int?) ?? 0,
    );
  }

  final int id;
  final String title;
  final String artist;
  final String album;
  final int durationMs;
  final String path;
  final int sizeBytes;
  final int modifiedSeconds;

  // Android reports a missing artist or album as the text "<unknown>".
  String get displayArtist => artist.isEmpty || artist == '<unknown>' ? 'Unknown artist' : artist;
  String get displayAlbum => album.isEmpty || album == '<unknown>' ? 'Unknown album' : album;

  static String _fileName(String path) {
    final slash = path.lastIndexOf('/');
    return slash >= 0 ? path.substring(slash + 1) : path;
  }
}

/// What a scan into the core's library did. `missing` songs are in the library but were not in this listing;
/// nothing is deleted.
class ScanSummary {
  const ScanSummary({
    required this.code,
    required this.added,
    required this.updated,
    required this.unchanged,
    required this.failed,
    required this.missing,
    required this.cancelled,
    required this.listed,
    required this.listingMs,
    required this.coreMs,
  });

  factory ScanSummary.fromMap(Map<Object?, Object?> m) => ScanSummary(
        code: (m['code'] as int?) ?? -1,
        added: (m['added'] as int?) ?? 0,
        updated: (m['updated'] as int?) ?? 0,
        unchanged: (m['unchanged'] as int?) ?? 0,
        failed: (m['failed'] as int?) ?? 0,
        missing: (m['missing'] as int?) ?? 0,
        cancelled: ((m['cancelled'] as int?) ?? 0) != 0,
        listed: (m['listed'] as int?) ?? 0,
        listingMs: (m['listingMs'] as int?) ?? 0,
        coreMs: (m['coreMs'] as int?) ?? 0,
      );

  final int code; // 0 = ok, 7 = a scan was already running
  final int added;
  final int updated;
  final int unchanged;
  final int failed;
  final int missing;
  final bool cancelled;
  final int listed;
  final int listingMs;
  final int coreMs;

  @override
  String toString() => 'Listed $listed in $listingMs ms; core ${coreMs / 1000} s: '
      '$added added, $updated updated, $unchanged unchanged, $failed unreadable, $missing missing'
      '${cancelled ? ' (cancelled)' : ''}';
}

/// The phone's own music library, through the Android shell (MainActivity, MediaScanner).
class DeviceLibrary {
  static Future<AudioAccess> access() async =>
      AudioAccess.parse(await _channel.invokeMethod<String>('audioPermissionStatus'));

  /// Shows the system permission dialog if it can still be shown.
  static Future<AudioAccess> requestAccess() async =>
      AudioAccess.parse(await _channel.invokeMethod<String>('requestAudioPermission'));

  static Future<void> openAppSettings() => _channel.invokeMethod<void>('openAppSettings');

  /// Lists the phone's music and stores it in the core's library database (the core reads the tags).
  /// Takes a while the first time; watch `LyricEngine.scanProcessed` for progress.
  static Future<ScanSummary> scanIntoCore() async {
    final raw = await _channel.invokeMethod<Map<Object?, Object?>>('libraryScan');
    return ScanSummary.fromMap(raw ?? const {});
  }

  /// Reads every music row from the media index, sorted by title. Needs [AudioAccess.granted].
  static Future<List<DeviceSong>> scan() async {
    final raw = await _channel.invokeMethod<List<Object?>>('scanMediaStore') ?? const [];
    return raw.map((row) => DeviceSong.fromMap((row as Map).cast<Object?, Object?>())).toList();
  }
}
