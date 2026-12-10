import 'package:flutter/material.dart';

import '../app/services.dart';
import '../core/library_api.dart';
import '../core/models.dart';
import '../core/taste_model.dart';
import 'extras.dart';
import 'nav.dart';
import 'theme.dart';
import 'widgets.dart';

Future<T?> showLyricSheet<T>(BuildContext context, {required WidgetBuilder builder}) =>
    showModalBottomSheet<T>(
      context: context,
      isScrollControlled: true,
      useSafeArea: true,
      backgroundColor: Tk.surface2,
      builder: builder,
    );

// ---------------------------------------------------------------- song info (S-28)

String _fileName(String path) {
  final cut = path.lastIndexOf('/');
  final name = cut < 0 ? path : path.substring(cut + 1);
  return Uri.decodeComponent(name);
}

/// What Lyric knows about a song: tags, length, plays and file. Fixing tags is coming soon.
Future<void> showSongInfo(BuildContext context, Track track) {
  final rows = <(String, String)>[
    ('Title', track.title),
    ('Artist', track.displayArtist),
    ('Album', track.displayAlbum),
    if (track.albumArtist.isNotEmpty) ('Album artist', track.albumArtist),
    if (track.genre.isNotEmpty) ('Genre', track.genre),
    if (track.year > 0) ('Year', '${track.year}'),
    if (track.trackNumber > 0) ('Track number', '${track.trackNumber}'),
    ('Length', formatClock(track.durationMs)),
    ('Played', track.playCount == 1 ? '1 time' : '${track.playCount} times'),
    ('File', _fileName(track.path)),
    ('Status', track.available ? 'On this phone' : 'Not on this phone'),
  ];
  return showLyricSheet<void>(
    context,
    builder: (sheetContext) => SafeArea(
      child: SingleChildScrollView(
        child: Column(
          mainAxisSize: MainAxisSize.min,
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            const SheetHandle(),
            const Padding(
              padding: EdgeInsets.fromLTRB(Tk.margin, 0, Tk.margin, Tk.m),
              child: Text('Song info', style: Tx.titleL),
            ),
            for (final r in rows)
              Padding(
                padding: const EdgeInsets.symmetric(horizontal: Tk.margin, vertical: 7),
                child: Row(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    SizedBox(width: 108, child: Text(r.$1, style: Tx.meta)),
                    Expanded(child: Text(r.$2, style: Tx.body)),
                  ],
                ),
              ),
            const ComingSoonTile(icon: Icons.edit_note_rounded, title: 'Fix tags', subtitle: 'Correct the title, artist and album'),
            const SizedBox(height: Tk.l),
          ],
        ),
      ),
    ),
  );
}

// ---------------------------------------------------------------- the three-dot menu of a song

/// The song menu: play next, add to queue, add to playlist, like, go to album or artist, remove from a playlist.
Future<void> showTrackMenu(BuildContext context, Track track, {int? playlistId}) {
  final services = context.services;
  final player = services.player;
  return showLyricSheet<void>(
    context,
    builder: (sheetContext) {
      void close() => Navigator.of(sheetContext).pop();
      return SafeArea(
        child: SingleChildScrollView(
          child: Column(
            mainAxisSize: MainAxisSize.min,
            children: [
              const SheetHandle(),
              Padding(
                padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.xs, Tk.margin, Tk.l),
                child: Row(
                  children: [
                    ArtImage(artKey: track.artKey, path: track.path, size: 52, radius: 10),
                    const SizedBox(width: Tk.m),
                    Expanded(
                      child: Column(
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: [
                          Text(track.title, maxLines: 1, overflow: TextOverflow.ellipsis, style: Tx.body.copyWith(fontSize: 16)),
                          Text(track.displayArtist, maxLines: 1, overflow: TextOverflow.ellipsis, style: Tx.meta),
                        ],
                      ),
                    ),
                  ],
                ),
              ),
              const Divider(height: 1),
              SheetAction(
                icon: Icons.playlist_play_rounded,
                label: 'Play next',
                onTap: () {
                  close();
                  player.playNext(track);
                  showToast(context, 'Will play next');
                },
              ),
              SheetAction(
                icon: Icons.queue_music_rounded,
                label: 'Add to queue',
                onTap: () {
                  close();
                  player.addToQueue(track);
                  showToast(context, 'Added to queue');
                },
              ),
              SheetAction(
                icon: Icons.playlist_add_rounded,
                label: 'Add to playlist',
                onTap: () {
                  close();
                  showAddToPlaylist(context, [track]);
                },
              ),
              SheetAction(
                icon: track.liked ? Icons.favorite_rounded : Icons.favorite_border_rounded,
                label: track.liked ? 'Remove from Liked songs' : 'Add to Liked songs',
                color: track.liked ? Tk.accent : null,
                onTap: () {
                  close();
                  likeWithUndo(context, track);
                },
              ),
              SheetAction(
                icon: Icons.thumb_down_alt_outlined,
                label: 'Not interested',
                onTap: () {
                  close();
                  leaveOut(context, track, mode: 'not_interested');
                },
              ),
              SheetAction(
                icon: Icons.snooze_rounded,
                label: 'Snooze for 30 days',
                onTap: () {
                  close();
                  leaveOut(context, track, mode: 'snooze');
                },
              ),
              if (track.artist.isNotEmpty)
                SheetAction(
                  icon: Icons.person_off_outlined,
                  label: 'Leave this artist out of suggestions',
                  onTap: () {
                    close();
                    leaveOut(context, track, mode: 'exclude', wholeArtist: true);
                  },
                ),
              if (track.album.isNotEmpty)
                SheetAction(
                  icon: Icons.album_rounded,
                  label: 'Go to album',
                  onTap: () {
                    close();
                    openAlbumOf(context, track);
                  },
                ),
              if (track.artist.isNotEmpty)
                SheetAction(
                  icon: Icons.person_rounded,
                  label: 'Go to artist',
                  onTap: () {
                    close();
                    openArtist(context, track.artist, coverPath: track.path);
                  },
                ),
              SheetAction(
                icon: Icons.info_outline_rounded,
                label: 'Song info',
                onTap: () {
                  close();
                  showSongInfo(context, track);
                },
              ),
              SheetAction(
                icon: Icons.mic_external_on_outlined,
                label: 'Karaoke (coming soon)',
                color: Tk.textTertiary,
                onTap: () {
                  close();
                  showComingSoon(context, 'Karaoke');
                },
              ),
              SheetAction(
                icon: Icons.devices_rounded,
                label: 'Connect to a device (coming soon)',
                color: Tk.textTertiary,
                onTap: () {
                  close();
                  showComingSoon(context, 'Lyric Connect');
                },
              ),
              SheetAction(
                icon: Icons.ios_share_rounded,
                label: 'Share (coming soon)',
                color: Tk.textTertiary,
                onTap: () {
                  close();
                  showComingSoon(context, 'Sharing');
                },
              ),
              if (playlistId != null)
                SheetAction(
                  icon: Icons.remove_circle_outline_rounded,
                  label: 'Remove from this playlist',
                  color: Tk.error,
                  onTap: () {
                    close();
                    try {
                      services.library.removeFromPlaylist(playlistId, track.path);
                      showToast(
                        context,
                        'Removed from playlist',
                        actionLabel: 'Undo',
                        onAction: () => services.library.addToPlaylist(playlistId, [track.path]),
                      );
                    } on LibraryException catch (e) {
                      showToast(context, e.message);
                    }
                  },
                ),
              const SizedBox(height: Tk.s),
            ],
          ),
        ),
      );
    },
  );
}

/// Keeps a song (or its whole artist) out of suggestions and offers to take it back. "Not interested" also skips
/// the song when it is the one playing.
void leaveOut(BuildContext context, Track track, {required String mode, bool wholeArtist = false}) {
  final services = context.services;
  final api = services.library;
  try {
    if (wholeArtist) {
      api.excludeFromTaste(kind: 'artist', artist: track.artist);
    } else {
      api.excludeFromTaste(kind: 'song', path: track.path, mode: mode);
    }
  } on LibraryException catch (e) {
    showToast(context, e.message);
    return;
  }
  if (mode == 'not_interested' && services.player.latest.track?.path == track.path && services.player.latest.hasNext) {
    services.player.next();
  }
  final what = wholeArtist ? track.artist : '"${track.title}"';
  showToast(
    context,
    mode == 'snooze'
        ? '$what is snoozed for 30 days'
        : (wholeArtist ? '$what will not be suggested' : '"${track.title}" will not be suggested'),
    actionLabel: 'Undo',
    onAction: () {
      try {
        api.includeAgain(TasteItem(
          kind: wholeArtist ? 'artist' : 'song',
          subject: wholeArtist ? track.artist : track.id.toString(),
          mode: mode,
          until: 0,
          title: '',
          subtitle: '',
        ));
      } on LibraryException {
        // Nothing more to do: the list in Settings still offers "Include again".
      }
    },
  );
}

/// Likes or unlikes a song and offers to take it back.
void likeWithUndo(BuildContext context, Track track) {
  final player = context.services.player;
  final error = player.toggleLike(track);
  if (error != null) {
    showToast(context, error);
    return;
  }
  showToast(
    context,
    track.liked ? 'Removed from Liked songs' : 'Added to Liked songs',
    actionLabel: 'Undo',
    onAction: () => player.toggleLike(track.copyWith(liked: !track.liked)),
  );
}

// ---------------------------------------------------------------- add to playlist

Future<void> showAddToPlaylist(BuildContext context, List<Track> tracks) {
  final library = context.services.library;
  return showLyricSheet<void>(
    context,
    builder: (sheetContext) => _AddToPlaylistSheet(
      tracks: tracks,
      library: library,
      onDone: (message) {
        Navigator.of(sheetContext).pop();
        showToast(context, message);
      },
      askName: () => showNameDialog(sheetContext, title: 'New playlist', confirmLabel: 'Create'),
    ),
  );
}

class _AddToPlaylistSheet extends StatefulWidget {
  const _AddToPlaylistSheet({
    required this.tracks,
    required this.library,
    required this.onDone,
    required this.askName,
  });

  final List<Track> tracks;
  final LibraryApi library;
  final void Function(String message) onDone;
  final Future<String?> Function() askName;

  @override
  State<_AddToPlaylistSheet> createState() => _AddToPlaylistSheetState();
}

class _AddToPlaylistSheetState extends State<_AddToPlaylistSheet> {
  late final List<Playlist> _playlists = widget.library.playlists().playlists;
  late final Set<int> _containing =
      widget.tracks.length == 1 ? widget.library.playlistsContaining(widget.tracks.first.path) : <int>{};

  List<String> get _paths => widget.tracks.map((t) => t.path).toList();

  void _addTo(Playlist playlist) {
    try {
      final added = widget.library.addToPlaylist(playlist.id, _paths);
      widget.onDone(added == 0 ? 'Already in "${playlist.name}"' : 'Added to "${playlist.name}"');
    } on LibraryException catch (e) {
      widget.onDone(e.message);
    }
  }

  Future<void> _create() async {
    final name = await widget.askName();
    if (name == null) return;
    try {
      final id = widget.library.createPlaylist(name);
      final added = widget.library.addToPlaylist(id, _paths);
      widget.onDone(added == 0 ? 'Created "$name"' : 'Added to new playlist "$name"');
    } on LibraryException catch (e) {
      widget.onDone(e.message);
    }
  }

  @override
  Widget build(BuildContext context) {
    final height = MediaQuery.sizeOf(context).height * 0.62;
    return SafeArea(
      child: SizedBox(
        height: height,
        child: Column(
          children: [
            const SheetHandle(),
            Padding(
              padding: const EdgeInsets.fromLTRB(Tk.margin, 0, Tk.margin, Tk.m),
              child: Align(alignment: Alignment.centerLeft, child: Text('Add to playlist', style: Tx.titleM)),
            ),
            SheetAction(icon: Icons.add_rounded, label: 'New playlist', color: Tk.accent, onTap: _create),
            const Divider(height: 1),
            Expanded(
              child: _playlists.isEmpty
                  ? const Center(child: Text('No playlists yet', style: Tx.meta))
                  : ListView.builder(
                      itemCount: _playlists.length,
                      itemBuilder: (context, i) {
                        final p = _playlists[i];
                        final inside = _containing.contains(p.id);
                        return InkWell(
                          onTap: () => _addTo(p),
                          child: Padding(
                            padding: const EdgeInsets.symmetric(horizontal: Tk.margin, vertical: Tk.s),
                            child: Row(
                              children: [
                                ArtImage(
                                  artKey: p.artKey,
                                  path: p.coverPath,
                                  size: 46,
                                  radius: 8,
                                  icon: Icons.queue_music_rounded,
                                ),
                                const SizedBox(width: Tk.m),
                                Expanded(
                                  child: Column(
                                    crossAxisAlignment: CrossAxisAlignment.start,
                                    children: [
                                      Text(p.name, maxLines: 1, overflow: TextOverflow.ellipsis, style: Tx.body),
                                      Text(songCount(p.trackCount), style: Tx.meta),
                                    ],
                                  ),
                                ),
                                if (inside) const Icon(Icons.check_rounded, color: Tk.accent),
                              ],
                            ),
                          ),
                        );
                      },
                    ),
            ),
          ],
        ),
      ),
    );
  }
}

// ---------------------------------------------------------------- a dialog that asks for a name

/// Asks for a text (a playlist name). Returns the trimmed text, or null if cancelled or left empty.
Future<String?> showNameDialog(
  BuildContext context, {
  required String title,
  String initial = '',
  String confirmLabel = 'Save',
}) {
  return showDialog<String>(
    context: context,
    builder: (_) => _NameDialog(title: title, initial: initial, confirmLabel: confirmLabel),
  );
}

class _NameDialog extends StatefulWidget {
  const _NameDialog({required this.title, required this.initial, required this.confirmLabel});

  final String title;
  final String initial;
  final String confirmLabel;

  @override
  State<_NameDialog> createState() => _NameDialogState();
}

class _NameDialogState extends State<_NameDialog> {
  late final TextEditingController _controller = TextEditingController(text: widget.initial);

  @override
  void dispose() {
    _controller.dispose();
    super.dispose();
  }

  void _submit() {
    final text = _controller.text.trim();
    Navigator.of(context).pop(text.isEmpty ? null : text);
  }

  @override
  Widget build(BuildContext context) {
    return AlertDialog(
      title: Text(widget.title, style: Tx.titleM),
      content: TextField(
        controller: _controller,
        autofocus: true,
        maxLength: 100,
        textCapitalization: TextCapitalization.sentences,
        decoration: const InputDecoration(hintText: 'Name', counterText: ''),
        onSubmitted: (_) => _submit(),
      ),
      actions: [
        TextButton(onPressed: () => Navigator.of(context).pop(), child: const Text('Cancel')),
        TextButton(onPressed: _submit, child: Text(widget.confirmLabel)),
      ],
    );
  }
}
