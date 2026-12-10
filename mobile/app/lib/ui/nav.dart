import 'package:flutter/material.dart';

import '../core/models.dart';
import 'screens/collection_screen.dart';
import 'screens/lyrics_screen.dart';
import 'screens/now_playing_screen.dart';
import 'screens/search_screen.dart';

Future<T?> pushScreen<T>(BuildContext context, Widget screen) =>
    Navigator.of(context).push<T>(MaterialPageRoute<T>(builder: (_) => screen));

void openAlbum(BuildContext context, {required String album, required String artist, String coverPath = ''}) {
  pushScreen<void>(
    context,
    CollectionScreen(
      kind: CollectionKind.album,
      title: album.isEmpty ? 'Unknown album' : album,
      album: album,
      artist: artist,
      coverPath: coverPath,
    ),
  );
}

void openAlbumOf(BuildContext context, Track track) =>
    openAlbum(context, album: track.album, artist: track.albumOwner, coverPath: track.path);

void openArtist(BuildContext context, String name, {String coverPath = ''}) {
  pushScreen<void>(
    context,
    CollectionScreen(
      kind: CollectionKind.artist,
      title: name.isEmpty ? 'Unknown artist' : name,
      artist: name,
      coverPath: coverPath,
    ),
  );
}

void openPlaylist(BuildContext context, Playlist playlist) {
  pushScreen<void>(
    context,
    CollectionScreen(
      kind: CollectionKind.playlist,
      title: playlist.name,
      playlistId: playlist.id,
      coverPath: playlist.coverPath,
    ),
  );
}

void openLiked(BuildContext context) {
  pushScreen<void>(context, const CollectionScreen(kind: CollectionKind.liked, title: 'Liked songs'));
}

/// A page that fades in while rising a little: the motion between related views (player to lyrics, any tab to search).
Route<T> _riseRoute<T>(Widget page, {int ms = 360}) => PageRouteBuilder<T>(
      transitionDuration: Duration(milliseconds: ms),
      reverseTransitionDuration: Duration(milliseconds: ms - 90),
      pageBuilder: (context, animation, secondary) => page,
      transitionsBuilder: (context, animation, secondary, child) {
        if (MediaQuery.disableAnimationsOf(context)) return child;
        final curved = CurvedAnimation(parent: animation, curve: Curves.easeOutCubic, reverseCurve: Curves.easeInCubic);
        return FadeTransition(
          opacity: curved,
          child: SlideTransition(
            position: Tween<Offset>(begin: const Offset(0, 0.06), end: Offset.zero).animate(curved),
            child: child,
          ),
        );
      },
    );

/// The lyrics page, reached by tapping the lyric line in the player.
void openLyrics(BuildContext context) => Navigator.of(context).push<void>(_riseRoute<void>(const LyricsScreen()));

/// Search of the library (and, later, online), as a full-screen layer.
void openSearch(BuildContext context) => Navigator.of(context).push<void>(_riseRoute<void>(const SearchScreen(), ms: 300));

/// The full player slides up over everything.
void openNowPlaying(BuildContext context) {
  Navigator.of(context).push<void>(
    PageRouteBuilder<void>(
      transitionDuration: const Duration(milliseconds: 320),
      reverseTransitionDuration: const Duration(milliseconds: 260),
      pageBuilder: (context, animation, secondary) => const NowPlayingScreen(),
      transitionsBuilder: (context, animation, secondary, child) {
        final curved = CurvedAnimation(parent: animation, curve: Curves.easeOutCubic, reverseCurve: Curves.easeInCubic);
        return SlideTransition(
          position: Tween<Offset>(begin: const Offset(0, 1), end: Offset.zero).animate(curved),
          child: child,
        );
      },
    ),
  );
}
