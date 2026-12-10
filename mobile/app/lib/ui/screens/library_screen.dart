import 'dart:io';
import 'dart:math' as math;

import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../../core/library_api.dart';
import '../../core/lyric_scope.dart';
import '../../core/models.dart';
import '../../core/ui_prefs.dart';
import '../extras.dart';
import '../nav.dart';
import '../sheets.dart';
import '../theme.dart';
import '../widgets.dart';

enum _Segment { playlists, albums, artists, songs, podcasts, audiobooks }

/// Library: your playlists, and the music that belongs to Lyric itself (its own folder). Music found on the phone is
/// not here: it is in Downloads, after you ask Lyric to look for it in Settings.
class LibraryScreen extends StatefulWidget {
  const LibraryScreen({super.key, required this.onSearch, required this.onOpenSettings});

  final VoidCallback onSearch;
  final VoidCallback onOpenSettings;

  @override
  State<LibraryScreen> createState() => _LibraryScreenState();
}

class _LibraryScreenState extends State<LibraryScreen> {
  _Segment _segment = _Segment.playlists;

  @override
  Widget build(BuildContext context) {
    return SafeArea(
      bottom: false,
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Padding(
            padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.m, Tk.s, 0),
            child: Row(
              children: [
                const Expanded(child: Text('Library', style: Tx.titleL)),
                IconButton(
                  tooltip: 'Sort and layout, coming soon',
                  icon: const Icon(Icons.sort_rounded, color: Tk.textTertiary),
                  onPressed: () => showComingSoon(context, 'Sort and layout options'),
                ),
                IconButton(
                  tooltip: 'Search',
                  icon: const Icon(Icons.search_rounded, color: Tk.textSecondary),
                  onPressed: widget.onSearch,
                ),
                IconButton(
                  tooltip: 'Settings',
                  icon: const Icon(Icons.settings_outlined, color: Tk.textSecondary),
                  onPressed: widget.onOpenSettings,
                ),
              ],
            ),
          ),
          SizedBox(
            height: 56,
            child: ListView(
              scrollDirection: Axis.horizontal,
              padding: const EdgeInsets.symmetric(horizontal: Tk.margin, vertical: Tk.m),
              children: [
                for (final s in _Segment.values) ...[
                  Segment(
                    label: switch (s) {
                      _Segment.playlists => 'Playlists',
                      _Segment.albums => 'Albums',
                      _Segment.artists => 'Artists',
                      _Segment.songs => 'Songs',
                      _Segment.podcasts => 'Podcasts',
                      _Segment.audiobooks => 'Audiobooks',
                    },
                    selected: _segment == s,
                    onTap: () => setState(() => _segment = s),
                  ),
                  const SizedBox(width: Tk.s),
                ],
              ],
            ),
          ),
          Expanded(
            child: switch (_segment) {
              _Segment.playlists => const _PlaylistsTab(),
              _Segment.albums => const AlbumsTab(scope: ScopeKind.lyric),
              _Segment.artists => const ArtistsTab(scope: ScopeKind.lyric),
              _Segment.songs => const SongsTab(scope: ScopeKind.lyric),
              _Segment.podcasts => const ComingSoonPanel(
                  icon: Icons.podcasts_rounded,
                  title: 'Podcasts',
                  message: 'Subscribe to shows, resume to the second and download episodes.',
                ),
              _Segment.audiobooks => const ComingSoonPanel(
                  icon: Icons.menu_book_rounded,
                  title: 'Audiobooks',
                  message: 'Chapters, bookmarks and speed for audiobooks from your files.',
                ),
            },
          ),
        ],
      ),
    );
  }
}

// ---------------------------------------------------------------- playlists

class _PlaylistsTab extends StatefulWidget {
  const _PlaylistsTab();

  @override
  State<_PlaylistsTab> createState() => _PlaylistsTabState();
}

class _PlaylistsTabState extends State<_PlaylistsTab> with LibraryReloading<_PlaylistsTab> {
  PlaylistList _data = const PlaylistList(0, []);

  @override
  void reload() {
    try {
      final data = context.services.library.playlists();
      // A deleted playlist must not stay pinned.
      context.services.prefs.forgetMissingPlaylists(data.playlists.map((p) => p.id));
      setState(() => _data = data);
    } on LibraryException catch (e) {
      showToast(context, e.message);
    }
  }

  Future<void> _newPlaylist() async {
    final choice = await showLyricSheet<String>(
      context,
      builder: (sheetContext) => SafeArea(
        child: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            const SheetHandle(),
            SheetAction(
              icon: Icons.queue_music_rounded,
              label: 'New playlist',
              onTap: () => Navigator.of(sheetContext).pop('playlist'),
            ),
            SheetAction(
              icon: Icons.folder_outlined,
              label: 'New folder (coming soon)',
              color: Tk.textTertiary,
              onTap: () => Navigator.of(sheetContext).pop('folder'),
            ),
            const SizedBox(height: Tk.m),
          ],
        ),
      ),
    );
    if (!mounted) return;
    if (choice == 'folder') {
      showComingSoon(context, 'Playlist folders');
      return;
    }
    if (choice != 'playlist') return;
    final name = await showNameDialog(context, title: 'New playlist', confirmLabel: 'Create');
    if (name == null || !mounted) return;
    try {
      final id = context.services.library.createPlaylist(name);
      if (!mounted) return;
      openPlaylist(context, Playlist(id: id, name: name, trackCount: 0, coverPath: ''));
    } on LibraryException catch (e) {
      showToast(context, e.message);
    }
  }

  Future<void> _pinMenu({required String title, required bool pinned, required void Function(bool) setPinned}) {
    return showLyricSheet<void>(
      context,
      builder: (sheetContext) => SafeArea(
        child: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            const SheetHandle(),
            Padding(
              padding: const EdgeInsets.fromLTRB(Tk.margin, 0, Tk.margin, Tk.m),
              child: Align(alignment: Alignment.centerLeft, child: Text(title, style: Tx.titleM)),
            ),
            SheetAction(
              icon: pinned ? Icons.push_pin_outlined : Icons.push_pin_rounded,
              label: pinned ? 'Unpin from the top' : 'Pin to the top',
              onTap: () {
                Navigator.of(sheetContext).pop();
                setPinned(!pinned);
              },
            ),
            const SizedBox(height: Tk.m),
          ],
        ),
      ),
    );
  }

  @override
  Widget build(BuildContext context) {
    final prefs = context.services.prefs;
    return StreamBuilder<void>(
      stream: prefs.changes,
      builder: (context, _) {
        final byId = {for (final p in _data.playlists) p.id: p};
        final order = playlistRowOrder(
          playlistIds: [for (final p in _data.playlists) p.id],
          pinned: prefs.pinnedPlaylists.toSet(),
          likedPinned: prefs.likedPinned,
        );
        return ListView(
          padding: const EdgeInsets.only(bottom: kShellInset),
          children: [
            for (final token in order)
              if (token == 'liked')
                EntityRow(
                  key: const ValueKey('liked'),
                  artKey: 'liked',
                  path: '',
                  title: 'Liked songs',
                  subtitle: '${prefs.likedPinned ? 'Pinned · ' : ''}${songCount(_data.likedCount)}',
                  icon: Icons.favorite_rounded,
                  trailing: _RowTrailing(pinned: prefs.likedPinned, onMore: () => _pinMenu(
                        title: 'Liked songs',
                        pinned: prefs.likedPinned,
                        setPinned: (v) => prefs.likedPinned = v,
                      )),
                  onTap: () => openLiked(context),
                )
              else if (token == 'new')
                EntityRow(
                  key: const ValueKey('new'),
                  artKey: 'new-playlist',
                  path: '',
                  title: 'New playlist',
                  subtitle: 'Collect songs your way',
                  icon: Icons.add_rounded,
                  trailing: const SizedBox.shrink(),
                  onTap: _newPlaylist,
                )
              else if (byId[int.parse(token.substring(1))] != null)
                _playlistRow(prefs, byId[int.parse(token.substring(1))]!),
          ],
        );
      },
    );
  }

  Widget _playlistRow(UiPrefs prefs, Playlist p) {
    final pinned = prefs.isPinned(p.id);
    return EntityRow(
      key: ValueKey('p${p.id}'),
      artKey: p.artKey,
      path: p.coverPath,
      title: p.name,
      subtitle: '${pinned ? 'Pinned · ' : ''}${songCount(p.trackCount)}',
      icon: Icons.queue_music_rounded,
      trailing: _RowTrailing(
        pinned: pinned,
        onMore: () => _pinMenu(title: p.name, pinned: pinned, setPinned: (v) => prefs.setPinned(p.id, v)),
      ),
      onTap: () => openPlaylist(context, p),
    );
  }
}

/// The end of a playlist row: a pin mark when pinned, and a button for the pin menu.
class _RowTrailing extends StatelessWidget {
  const _RowTrailing({required this.pinned, required this.onMore});

  final bool pinned;
  final VoidCallback onMore;

  @override
  Widget build(BuildContext context) {
    return Row(
      mainAxisSize: MainAxisSize.min,
      children: [
        if (pinned) const Icon(Icons.push_pin_rounded, size: 17, color: Tk.info),
        IconButton(
          tooltip: 'More',
          icon: const Icon(Icons.more_vert_rounded, color: Tk.textTertiary),
          onPressed: onMore,
        ),
      ],
    );
  }
}

/// The empty state of the music lists: in Library it explains that this is Lyric's own music; in Downloads it points
/// to Settings, where the phone's music is added.
Widget _emptyFor(ScopeKind scope, {required IconData icon, required String what}) {
  if (scope == ScopeKind.lyric) {
    return EmptyState(
      icon: icon,
      title: 'No $what from Lyric yet',
      message: 'Music Lyric downloads is kept here, in its own folder. Music from your phone is in Downloads.',
    );
  }
  return EmptyState(
    icon: icon,
    title: 'No $what from this phone',
    message: 'Add music from this phone in Settings, Library, and it will be organised here.',
  );
}

// ---------------------------------------------------------------- albums

class AlbumsTab extends StatefulWidget {
  const AlbumsTab({super.key, required this.scope});

  /// Lyric's own music (Library) or music found on the phone (Downloads).
  final ScopeKind scope;

  @override
  State<AlbumsTab> createState() => _AlbumsTabState();
}

class _AlbumsTabState extends State<AlbumsTab> with LibraryReloading<AlbumsTab> {
  List<Album> _albums = const [];
  bool _loaded = false;

  @override
  void reload() {
    try {
      setState(() {
        _albums = [
          for (final a in context.services.library.albums())
            if (widget.scope.matches(context.services.scope, a.coverPath)) a,
        ];
        _loaded = true;
      });
    } on LibraryException catch (e) {
      showToast(context, e.message);
    }
  }

  @override
  Widget build(BuildContext context) {
    if (_loaded && _albums.isEmpty) {
      return _emptyFor(widget.scope, icon: Icons.album_rounded, what: 'albums');
    }
    return LayoutBuilder(
      builder: (context, constraints) {
        final cardWidth = math.max(120.0, (constraints.maxWidth - 2 * Tk.margin - Tk.l) / 2);
        return GridView.builder(
          padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.s, Tk.margin, kShellInset),
          gridDelegate: SliverGridDelegateWithFixedCrossAxisCount(
            crossAxisCount: 2,
            mainAxisSpacing: Tk.xl,
            crossAxisSpacing: Tk.l,
            childAspectRatio: cardWidth / (cardWidth + 48),
          ),
          itemCount: _albums.length,
          itemBuilder: (context, i) {
            final a = _albums[i];
            return CoverCard(
              artKey: a.artKey,
              path: a.coverPath,
              title: a.displayAlbum,
              subtitle: a.displayArtist,
              size: cardWidth,
              onTap: () => openAlbum(context, album: a.album, artist: a.artist, coverPath: a.coverPath),
            );
          },
        );
      },
    );
  }
}

// ---------------------------------------------------------------- artists

class ArtistsTab extends StatefulWidget {
  const ArtistsTab({super.key, required this.scope});

  /// Lyric's own music (Library) or music found on the phone (Downloads).
  final ScopeKind scope;

  @override
  State<ArtistsTab> createState() => _ArtistsTabState();
}

class _ArtistsTabState extends State<ArtistsTab> with LibraryReloading<ArtistsTab> {
  List<Artist> _artists = const [];
  bool _loaded = false;

  @override
  void reload() {
    try {
      setState(() {
        _artists = [
          for (final a in context.services.library.artists())
            if (widget.scope.matches(context.services.scope, a.coverPath)) a,
        ];
        _loaded = true;
      });
    } on LibraryException catch (e) {
      showToast(context, e.message);
    }
  }

  @override
  Widget build(BuildContext context) {
    if (_loaded && _artists.isEmpty) {
      return _emptyFor(widget.scope, icon: Icons.person_rounded, what: 'artists');
    }
    return ListView.builder(
      padding: const EdgeInsets.only(bottom: kShellInset),
      itemExtent: 66,
      itemCount: _artists.length,
      itemBuilder: (context, i) {
        final a = _artists[i];
        return EntityRow(
          artKey: a.artKey,
          path: a.coverPath,
          title: a.displayName,
          subtitle: '${songCount(a.trackCount)}${a.albumCount > 1 ? ' · ${a.albumCount} albums' : ''}',
          circle: true,
          icon: Icons.person_rounded,
          onTap: () => openArtist(context, a.name, coverPath: a.coverPath),
        );
      },
    );
  }
}

// ---------------------------------------------------------------- songs (loaded a page at a time)

class SongsTab extends StatefulWidget {
  const SongsTab({super.key, required this.scope});

  /// Lyric's own music (Library) or music found on the phone (Downloads).
  final ScopeKind scope;

  @override
  State<SongsTab> createState() => _SongsTabState();
}

class _SongsTabState extends State<SongsTab> with LibraryReloading<SongsTab> {
  static const _pageSize = 200;
  final Map<int, List<Track>> _pages = {};
  final Set<int> _requested = {};
  int _total = 0;
  bool _loaded = false;
  List<(String, int)> _letters = const [];
  final ScrollController _scroll = ScrollController();

  @override
  void dispose() {
    _scroll.dispose();
    super.dispose();
  }

  @override
  void reload() {
    _pages.clear();
    _requested.clear();
    _loadPage(0);
    try {
      _letters = _filtered ? const [] : context.services.library.songIndex();
    } on LibraryException {
      _letters = const [];
    }
  }

  /// Jumps the list so that row [offset] is at the top.
  void _jumpTo(int offset) {
    if (!_scroll.hasClients) return;
    final max = _scroll.position.maxScrollExtent;
    _scroll.jumpTo((offset * 60.0).clamp(0.0, max));
  }

  /// Lyric's own folder is a small part of the library, so its songs are picked out of the whole list. The phone's
  /// songs are read a page at a time, unless Lyric's folder exists (then the two sides must be told apart first).
  bool get _filtered => widget.scope == ScopeKind.lyric || Directory(context.services.scope.root).existsSync();

  void _loadFiltered() {
    final all = context.services.library.songs(offset: 0, limit: 1000000);
    final scope = context.services.scope;
    final mine = [for (final t in all.tracks) if (widget.scope.matches(scope, t.path)) t];
    setState(() {
      _total = mine.length;
      for (var p = 0; p * _pageSize < mine.length || p == 0; p++) {
        _pages[p] = mine.sublist(p * _pageSize, math.min(mine.length, (p + 1) * _pageSize));
      }
      _loaded = true;
    });
  }

  void _loadPage(int page) {
    if (_pages.containsKey(page)) return;
    try {
      if (_filtered) {
        _loadFiltered();
        return;
      }
      final result = context.services.library.songs(offset: page * _pageSize, limit: _pageSize);
      setState(() {
        _total = result.total;
        _pages[page] = result.tracks;
        _loaded = true;
      });
    } on LibraryException catch (e) {
      showToast(context, e.message);
    }
  }

  Track? _trackAt(int index) {
    final page = index ~/ _pageSize;
    final list = _pages[page];
    if (list == null) {
      if (_requested.add(page)) {
        WidgetsBinding.instance.addPostFrameCallback((_) {
          if (mounted) _loadPage(page);
        });
      }
      return null;
    }
    final inPage = index % _pageSize;
    return inPage < list.length ? list[inPage] : null;
  }

  void _play(Track track) {
    final error = context.services.player.playContext({'kind': 'library', 'sort': 'title', 'start': track.path});
    if (error != null) showToast(context, error);
  }

  @override
  Widget build(BuildContext context) {
    if (_loaded && _total == 0) {
      return _emptyFor(widget.scope, icon: Icons.music_note_rounded, what: 'songs');
    }
    final list = ListView.builder(
      controller: _scroll,
      padding: const EdgeInsets.only(bottom: kShellInset),
      itemExtent: 60,
      itemCount: _total,
      itemBuilder: (context, i) {
        final track = _trackAt(i);
        if (track == null) return const SizedBox(height: 60);
        return TrackTile(
          key: ValueKey('song-$i-${track.path}'),
          track: track,
          onTap: () => _play(track),
          onMenu: () => showTrackMenu(context, track),
        );
      },
    );
    // A letter strip is only worth its width when the list is long.
    if (_total < 60 || _letters.length < 4) return list;
    return Stack(
      children: [
        list,
        Positioned(
          right: 0,
          top: Tk.s,
          bottom: Tk.s,
          child: _LetterStrip(letters: _letters, onJump: _jumpTo),
        ),
      ],
    );
  }
}

/// The letters down the edge of the Songs list: touch or drag to jump to a letter.
class _LetterStrip extends StatefulWidget {
  const _LetterStrip({required this.letters, required this.onJump});

  final List<(String, int)> letters;
  final ValueChanged<int> onJump;

  @override
  State<_LetterStrip> createState() => _LetterStripState();
}

class _LetterStripState extends State<_LetterStrip> {
  int? _active;

  void _touch(double dy, double height) {
    final count = widget.letters.length;
    final index = (dy / height * count).floor().clamp(0, count - 1);
    if (index != _active) {
      setState(() => _active = index);
      widget.onJump(widget.letters[index].$2);
    }
  }

  @override
  Widget build(BuildContext context) {
    return LayoutBuilder(
      builder: (context, constraints) {
        final height = constraints.maxHeight;
        return GestureDetector(
          behavior: HitTestBehavior.opaque,
          onVerticalDragStart: (d) => _touch(d.localPosition.dy, height),
          onVerticalDragUpdate: (d) => _touch(d.localPosition.dy, height),
          onVerticalDragEnd: (_) => setState(() => _active = null),
          onTapDown: (d) => _touch(d.localPosition.dy, height),
          onTapUp: (_) => setState(() => _active = null),
          child: SizedBox(
            width: 30,
            child: Column(
              mainAxisAlignment: MainAxisAlignment.spaceEvenly,
              children: [
                for (var i = 0; i < widget.letters.length; i++)
                  Text(
                    widget.letters[i].$1,
                    style: Tx.label.copyWith(
                      fontSize: 11,
                      color: i == _active ? Tk.accent : Tk.textTertiary,
                      fontWeight: i == _active ? FontWeight.w600 : FontWeight.w400,
                    ),
                  ),
              ],
            ),
          ),
        );
      },
    );
  }
}
