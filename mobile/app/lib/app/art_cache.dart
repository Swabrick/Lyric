import 'package:flutter/services.dart';

/// Cover art for the screens. The Android shell cuts one small JPEG per album and caches it; this class asks for it
/// once per album and size, and remembers the answer (also "no art") for the rest of the run.
class ArtCache {
  static const _channel = MethodChannel('com.booker.lyric/playback');

  final Map<String, Future<String?>> _paths = {};

  /// The file path of the cover for [key] (an album, usually), cut from the song at [path]; null if there is none.
  Future<String?> load(String key, String path, int size) =>
      _paths.putIfAbsent('$key@$size', () => _fetch(key, path, size));

  Future<String?> _fetch(String key, String path, int size) async {
    try {
      return await _channel.invokeMethod<String>('art', {'key': key, 'path': path, 'size': size});
    } catch (_) {
      return null;
    }
  }
}
