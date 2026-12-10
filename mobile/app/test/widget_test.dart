import 'package:flutter_test/flutter_test.dart';
import 'package:lyric/core/art_palette.dart';
import 'package:lyric/core/lyric_scope.dart';
import 'package:lyric/core/online_model.dart';
import 'package:lyric/core/ui_prefs.dart';

// Replaces the template counter test, which tested an app class that does not exist in Lyric. These are fast tests of
// the interface's own logic; the larger set is `dart run tool/core_checks.dart`.
void main() {
  test('Liked songs lead when pinned and New playlist is always last', () {
    final order = playlistRowOrder(playlistIds: [1, 2, 3], pinned: {3}, likedPinned: true);
    expect(order, ['liked', 'p3', 'p1', 'p2', 'new']);
    expect(playlistRowOrder(playlistIds: [], pinned: {}, likedPinned: false).last, 'new');
  });

  test('Unpinned Liked songs sit after the pinned playlists', () {
    final order = playlistRowOrder(playlistIds: [1, 2, 3], pinned: {2}, likedPinned: false);
    expect(order, ['p2', 'liked', 'p1', 'p3', 'new']);
  });

  test('Lyric folder scope tells Lyric music from phone music', () {
    const scope = LyricScope('/data/files/Lyric');
    expect(scope.owns('/data/files/Lyric/a.mp3'), isTrue);
    expect(scope.owns('/data/files/LyricOther/a.mp3'), isFalse);
    expect(ScopeKind.device.matches(scope, '/sdcard/Music/a.mp3'), isTrue);
  });

  test('A brown cover is tinted blue, never brown', () {
    final hue = rgbToHsl(ambientFor(const Rgb(170, 110, 50)).top).h;
    expect(hue, inInclusiveRange(180, 260));
  });

  test('Genre tile hues are blues and greens only', () {
    for (var i = 0; i < 60; i++) {
      expect(coolHue(i), inInclusiveRange(145, 235));
    }
  });
}
