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

/// The phone's own music library, through the Android shell (MainActivity, MediaScanner).
class DeviceLibrary {
  static Future<AudioAccess> access() async =>
      AudioAccess.parse(await _channel.invokeMethod<String>('audioPermissionStatus'));

  /// Shows the system permission dialog if it can still be shown.
  static Future<AudioAccess> requestAccess() async =>
      AudioAccess.parse(await _channel.invokeMethod<String>('requestAudioPermission'));

  static Future<void> openAppSettings() => _channel.invokeMethod<void>('openAppSettings');

  /// Reads every music row from the media index, sorted by title. Needs [AudioAccess.granted].
  static Future<List<DeviceSong>> scan() async {
    final raw = await _channel.invokeMethod<List<Object?>>('scanMediaStore') ?? const [];
    return raw.map((row) => DeviceSong.fromMap((row as Map).cast<Object?, Object?>())).toList();
  }
}
