import 'package:flutter/material.dart';

import '../core/models.dart';
import 'screens/collection_screen.dart';
import 'screens/now_playing_screen.dart';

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
