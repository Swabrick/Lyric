/// Which songs belong to Lyric itself and which are just on the phone.
///
/// Lyric keeps its own folder (its downloads go there). The Library tab shows only what is in that folder (plus
/// playlists); music found on the phone is shown in Downloads, organised, and only after the user asked Lyric to
/// look for it in Settings. Pure Dart, checked in `tool/core_checks.dart`.
class LyricScope {
  const LyricScope(this.root);

  /// The folder of Lyric's own music, without a trailing slash.
  final String root;

  /// True for a song file inside Lyric's folder.
  bool owns(String path) => root.isNotEmpty && path.startsWith('$root/');
}

/// Which side of the line a list shows.
enum ScopeKind {
  /// Songs in Lyric's folder (the Library tab).
  lyric,

  /// Songs found on the phone (the Downloads tab).
  device,
}

extension ScopeKindMatch on ScopeKind {
  bool matches(LyricScope scope, String path) {
    final owned = scope.owns(path);
    return this == ScopeKind.lyric ? owned : !owned;
  }
}
