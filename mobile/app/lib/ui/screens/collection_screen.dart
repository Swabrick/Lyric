import 'dart:async';

import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../../core/library_api.dart';
import '../../core/models.dart';
import '../mini_player.dart';
import '../sheets.dart';
import '../theme.dart';
import '../widgets.dart';

enum CollectionKind { album, artist, playlist, liked }

/// A list of songs with a header: an album, an artist, a playlist, or the Liked songs. Play and Shuffle start the
/// whole list; tapping a song starts the list at that song.
class CollectionScreen extends StatefulWidget {
  const CollectionScreen({
    super.key,
    required this.kind,
    required this.title,
    this.album = '',
    this.artist = '',
    this.playlistId = 0,
    this.coverPath = '',
    this.embedded = false,
  });

  final CollectionKind kind;
  final String title;
  final String album;
  final String artist;
  final int playlistId;
  final String coverPath;

  /// True when shown as a tab (no back button, no mini player of its own).
  final bool embedded;

  @override
  State<CollectionScreen> createState() => _CollectionScreenState();
}

class _CollectionScreenState extends State<CollectionScreen> {
  List<Track> _tracks = const [];
  StreamSubscription<void>? _subscription;
  bool _started = false;
  late String _title = widget.title;
  bool _editing = false;

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    if (!_started) {
      _started = true;
      _load();
      _subscription = context.services.library.changes.listen((_) {
        if (mounted) _load();
      });
    }
  }

  @override
  void dispose() {
    _subscription?.cancel();
    super.dispose();
  }

  void _load() {
    final library = context.services.library;
    try {
      final tracks = switch (widget.kind) {
        CollectionKind.album => library.albumTracks(widget.album, widget.artist),
        CollectionKind.artist => library.artistTracks(widget.artist),
        CollectionKind.playlist => library.playlistTracks(widget.playlistId),
        CollectionKind.liked => library.liked(),
      };
      setState(() => _tracks = tracks);
    } on LibraryException catch (e) {
      showToast(context, e.message);
    }
  }

  Map<String, Object?> get _request => switch (widget.kind) {
        CollectionKind.album => {'kind': 'album', 'album': widget.album, 'artist': widget.artist},
        CollectionKind.artist => {'kind': 'artist', 'artist': widget.artist},
        CollectionKind.playlist => {'kind': 'playlist', 'id': widget.playlistId},
        CollectionKind.liked => {'kind': 'liked'},
      };

  /// shuffle: -1 keeps the setting, 0 plays in order, 1 shuffles.
  void _play({int shuffle = -1, String? start}) {
    final error = context.services.player.playContext({
      ..._request,
      'shuffle': shuffle,
      if (start != null) 'start': start,
    });
    if (error != null) showToast(context, error);
  }

  String get _subtitle {
    final total = _tracks.fold<int>(0, (sum, t) => sum + t.durationMs);
    final count = songCount(_tracks.length);
    final time = _tracks.isEmpty ? '' : ' · ${formatTotal(total)}';
    switch (widget.kind) {
      case CollectionKind.album:
        final year = _tracks.isNotEmpty && _tracks.first.year > 0 ? '${_tracks.first.year} · ' : '';
        final who = widget.artist.isEmpty ? '' : '${widget.artist} · ';
        return '$who$year$count$time';
      default:
        return '$count$time';
    }
  }

  Future<void> _rename() async {
    final name = await showNameDialog(context, title: 'Rename playlist', initial: _title);
    if (name == null || !mounted) return;
    try {
      context.services.library.renamePlaylist(widget.playlistId, name);
      setState(() => _title = name);
    } on LibraryException catch (e) {
      showToast(context, e.message);
    }
  }

  /// Drag a row to a new place: the new order is sent to the core, and the list shows it at once.
  void _reorder(int oldIndex, int newIndex) {
    if (newIndex > oldIndex) newIndex -= 1;
    if (oldIndex == newIndex) return;
    final moved = List<Track>.of(_tracks);
    moved.insert(newIndex, moved.removeAt(oldIndex));
    setState(() => _tracks = moved);
    try {
      context.services.library.reorderPlaylist(widget.playlistId, moved.map((t) => t.path).toList());
    } on LibraryException catch (e) {
      showToast(context, e.message);
      _load();
    }
  }

  void _removeFromPlaylist(Track track) {
    final library = context.services.library;
    try {
      library.removeFromPlaylist(widget.playlistId, track.path);
      showToast(
        context,
        'Removed "${track.title}"',
        actionLabel: 'Undo',
        onAction: () => library.addToPlaylist(widget.playlistId, [track.path]),
      );
    } on LibraryException catch (e) {
      showToast(context, e.message);
    }
  }

  Widget _editRow(int index, Track track) {
    return Material(
      key: ValueKey('edit-${track.path}'),
      color: Tk.bg,
      child: SizedBox(
        height: 64,
        child: Padding(
          padding: const EdgeInsets.fromLTRB(Tk.l, 0, Tk.xs, 0),
          child: Row(
            children: [
              ReorderableDragStartListener(
                index: index,
                child: const SizedBox(
                  width: 44,
                  height: 64,
                  child: Icon(Icons.drag_handle_rounded, color: Tk.textSecondary),
                ),
              ),
              ArtImage(artKey: track.artKey, path: track.path, size: 42, radius: 8),
              const SizedBox(width: Tk.m),
              Expanded(
                child: Column(
                  mainAxisAlignment: MainAxisAlignment.center,
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Text(track.title, maxLines: 1, overflow: TextOverflow.ellipsis, style: Tx.body),
                    Text(track.displayArtist, maxLines: 1, overflow: TextOverflow.ellipsis, style: Tx.meta),
                  ],
                ),
              ),
              IconButton(
                tooltip: 'Remove from playlist',
                icon: const Icon(Icons.remove_circle_outline_rounded, color: Tk.error),
                onPressed: () => _removeFromPlaylist(track),
              ),
            ],
          ),
        ),
      ),
    );
  }

  Future<void> _delete() async {
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (dialogContext) => AlertDialog(
        title: Text('Delete "$_title"?', style: Tx.titleM),
        content: const Text('The songs stay in your library.', style: Tx.bodyL),
        actions: [
          TextButton(onPressed: () => Navigator.of(dialogContext).pop(false), child: const Text('Cancel')),
          TextButton(
            onPressed: () => Navigator.of(dialogContext).pop(true),
            child: const Text('Delete', style: TextStyle(color: Tk.error)),
          ),
        ],
      ),
    );
    if (confirmed != true || !mounted) return;
    try {
      context.services.library.deletePlaylist(widget.playlistId);
      Navigator.of(context).pop();
    } on LibraryException catch (e) {
      showToast(context, e.message);
    }
  }

  /// Play and Shuffle. When this very list is the one playing they act on it where it is: Play pauses and resumes,
  /// Shuffle switches shuffle on or off WITHOUT changing the song. Otherwise they start the list.
  Widget _buttons() {
    final player = context.services.player;
    final myKey = contextKeyOf(_request);
    return StreamBuilder<PlayerSnapshot>(
      stream: player.snapshots,
      initialData: player.latest,
      builder: (context, snap) {
        final s = snap.data ?? const PlayerSnapshot();
        final mine = s.hasTrack && !s.restored && s.contextKey == myKey && s.state != 3;
        final String playLabel = mine ? (s.isPlaying ? 'Pause' : 'Resume') : 'Play';
        final IconData playIcon = mine && s.isPlaying ? Icons.pause_rounded : Icons.play_arrow_rounded;
        return Row(
          mainAxisAlignment: MainAxisAlignment.center,
          children: [
            PillButton(
              label: playLabel,
              icon: playIcon,
              onTap: _tracks.isEmpty
                  ? null
                  : () {
                      if (mine) {
                        final error = player.togglePlay();
                        if (error != null) showToast(context, error);
                      } else {
                        _play(shuffle: 0);
                      }
                    },
            ),
            const SizedBox(width: Tk.m),
            PillButton(
              label: mine && s.shuffle ? 'Shuffle on' : 'Shuffle',
              icon: Icons.shuffle_rounded,
              filled: mine && s.shuffle,
              onTap: _tracks.isEmpty
                  ? null
                  : () {
                      if (mine) {
                        player.toggleShuffle(); // silent: the song keeps playing, only what comes next changes
                      } else {
                        _play(shuffle: 1);
                      }
                    },
            ),
          ],
        );
      },
    );
  }

  Widget _cover() {
    switch (widget.kind) {
      case CollectionKind.liked:
        return Container(
          width: 200,
          height: 200,
          decoration: BoxDecoration(
            borderRadius: BorderRadius.circular(20),
            gradient: const LinearGradient(
              begin: Alignment.topLeft,
              end: Alignment.bottomRight,
              colors: [Color(0xFF3A3F55), Color(0xFF14171B)],
            ),
          ),
          child: const Icon(Icons.favorite_rounded, size: 72, color: Tk.accent),
        );
      case CollectionKind.artist:
        return ArtImage(
          artKey: 'artist:${widget.artist}',
          path: widget.coverPath.isNotEmpty ? widget.coverPath : (_tracks.isNotEmpty ? _tracks.first.path : ''),
          size: 180,
          circle: true,
          icon: Icons.person_rounded,
        );
      case CollectionKind.playlist:
        return ArtImage(
          artKey: 'playlist:${widget.playlistId}',
          path: _tracks.isNotEmpty ? _tracks.first.path : widget.coverPath,
          size: 200,
          radius: 20,
          icon: Icons.queue_music_rounded,
        );
      case CollectionKind.album:
        return ArtImage(
          artKey: _tracks.isNotEmpty ? _tracks.first.artKey : 'album:${widget.artist}\u001f${widget.album}',
          path: _tracks.isNotEmpty ? _tracks.first.path : widget.coverPath,
          size: 220,
          radius: 20,
          icon: Icons.album_rounded,
        );
    }
  }

  String get _emptyMessage => switch (widget.kind) {
        CollectionKind.liked => 'Tap the heart on a song and it will be here.',
        CollectionKind.playlist => 'Add songs from any song menu: three dots, then Add to playlist.',
        _ => 'There are no songs here.',
      };

  @override
  Widget build(BuildContext context) {
    final isPlaylist = widget.kind == CollectionKind.playlist;
    final body = CustomScrollView(
      slivers: [
        SliverAppBar(
          pinned: true,
          automaticallyImplyLeading: !widget.embedded,
          backgroundColor: Tk.bg,
          surfaceTintColor: Colors.transparent,
          actions: [
            if (isPlaylist && _editing)
              TextButton(
                onPressed: () => setState(() => _editing = false),
                child: Text('Done', style: Tx.body.copyWith(color: Tk.accent)),
              )
            else if (isPlaylist)
              PopupMenuButton<String>(
                icon: const Icon(Icons.more_vert_rounded),
                color: Tk.surface3,
                onSelected: (value) {
                  switch (value) {
                    case 'rename':
                      _rename();
                    case 'edit':
                      setState(() => _editing = true);
                    default:
                      _delete();
                  }
                },
                itemBuilder: (context) => const [
                  PopupMenuItem<String>(value: 'edit', child: Text('Edit order and songs')),
                  PopupMenuItem<String>(value: 'rename', child: Text('Rename')),
                  PopupMenuItem<String>(value: 'delete', child: Text('Delete playlist')),
                ],
              ),
          ],
        ),
        SliverToBoxAdapter(
          child: Padding(
            padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.s, Tk.margin, Tk.xl),
            child: Column(
              children: [
                _cover(),
                const SizedBox(height: Tk.xl),
                Text(_title, style: Tx.titleL, textAlign: TextAlign.center, maxLines: 2, overflow: TextOverflow.ellipsis),
                const SizedBox(height: Tk.xs),
                Text(_subtitle, style: Tx.meta, textAlign: TextAlign.center),
                const SizedBox(height: Tk.xl),
                _buttons(),
              ],
            ),
          ),
        ),
        if (_tracks.isEmpty)
          SliverToBoxAdapter(
            child: Padding(
              padding: const EdgeInsets.only(top: Tk.xl),
              child: EmptyState(
                icon: widget.kind == CollectionKind.liked ? Icons.favorite_border_rounded : Icons.music_note_rounded,
                title: 'Nothing here yet',
                message: _emptyMessage,
              ),
            ),
          )
        else if (_editing && isPlaylist)
          SliverReorderableList(
            itemCount: _tracks.length,
            onReorder: _reorder,
            itemBuilder: (context, i) => _editRow(i, _tracks[i]),
          )
        else
          SliverList.builder(
            itemCount: _tracks.length,
            itemBuilder: (context, i) {
              final track = _tracks[i];
              return TrackTile(
                key: ValueKey('${widget.kind.name}-$i-${track.path}'),
                track: track,
                index: widget.kind == CollectionKind.album ? (track.trackNumber > 0 ? track.trackNumber : i + 1) : null,
                subtitle: widget.kind == CollectionKind.album || widget.kind == CollectionKind.artist
                    ? (widget.kind == CollectionKind.artist ? track.displayAlbum : track.displayArtist)
                    : '${track.displayArtist} · ${track.displayAlbum}',
                onTap: () => _play(start: track.path),
                onMenu: () => showTrackMenu(context, track, playlistId: isPlaylist ? widget.playlistId : null),
              );
            },
          ),
        SliverToBoxAdapter(child: SizedBox(height: widget.embedded ? kShellInset : kDetailInset)),
      ],
    );
    return widget.embedded ? body : DetailScaffold(child: body);
  }
}
