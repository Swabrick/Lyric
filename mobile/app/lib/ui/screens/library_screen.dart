import 'dart:math' as math;

import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../../core/library_api.dart';
import '../../core/models.dart';
import '../nav.dart';
import '../sheets.dart';
import '../theme.dart';
import '../widgets.dart';

enum _Segment { playlists, albums, artists, songs }

/// Library: playlists, albums, artists and all songs.
class LibraryScreen extends StatefulWidget {
  const LibraryScreen({super.key, required this.onSearch, required this.onOpenSettings});

  final VoidCallback onSearch;
  final VoidCallback onOpenSettings;

  @override
  State<LibraryScreen> createState() => _LibraryScreenState();
}

class _LibraryScreenState extends State<LibraryScreen> {
  _Segment _segment = _Segment.albums;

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
              _Segment.albums => const _AlbumsTab(),
              _Segment.artists => const _ArtistsTab(),
              _Segment.songs => const _SongsTab(),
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
      setState(() => _data = context.services.library.playlists());
    } on LibraryException catch (e) {
      showToast(context, e.message);
    }
  }

  Future<void> _create() async {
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

  @override
  Widget build(BuildContext context) {
    final playlists = _data.playlists;
    return ListView(
      padding: const EdgeInsets.only(bottom: kShellInset),
      children: [
        EntityRow(
          artKey: 'liked',
          path: '',
          title: 'Liked songs',
          subtitle: songCount(_data.likedCount),
          icon: Icons.favorite_rounded,
          onTap: () => openLiked(context),
        ),
        EntityRow(
          artKey: 'new-playlist',
          path: '',
          title: 'New playlist',
          subtitle: 'Collect songs your way',
          icon: Icons.add_rounded,
          trailing: const SizedBox.shrink(),
          onTap: _create,
        ),
        if (playlists.isEmpty)
          const Padding(
            padding: EdgeInsets.fromLTRB(Tk.margin, Tk.xxl, Tk.margin, 0),
            child: Text('Playlists you make will be listed here.', style: Tx.meta),
          ),
        for (final p in playlists)
          EntityRow(
            key: ValueKey('p${p.id}'),
            artKey: p.artKey,
            path: p.coverPath,
            title: p.name,
            subtitle: songCount(p.trackCount),
            icon: Icons.queue_music_rounded,
            onTap: () => openPlaylist(context, p),
          ),
      ],
    );
  }
}

// ---------------------------------------------------------------- albums

class _AlbumsTab extends StatefulWidget {
  const _AlbumsTab();

  @override
  State<_AlbumsTab> createState() => _AlbumsTabState();
}

class _AlbumsTabState extends State<_AlbumsTab> with LibraryReloading<_AlbumsTab> {
  List<Album> _albums = const [];
  bool _loaded = false;

  @override
  void reload() {
    try {
      setState(() {
        _albums = context.services.library.albums();
        _loaded = true;
      });
    } on LibraryException catch (e) {
      showToast(context, e.message);
    }
  }

  @override
  Widget build(BuildContext context) {
    if (_loaded && _albums.isEmpty) {
      return const EmptyState(
        icon: Icons.album_rounded,
        title: 'No albums yet',
        message: 'Add your music from Home or Settings and your albums appear here.',
      );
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

class _ArtistsTab extends StatefulWidget {
  const _ArtistsTab();

  @override
  State<_ArtistsTab> createState() => _ArtistsTabState();
}

class _ArtistsTabState extends State<_ArtistsTab> with LibraryReloading<_ArtistsTab> {
  List<Artist> _artists = const [];
  bool _loaded = false;

  @override
  void reload() {
    try {
      setState(() {
        _artists = context.services.library.artists();
        _loaded = true;
      });
    } on LibraryException catch (e) {
      showToast(context, e.message);
    }
  }

  @override
  Widget build(BuildContext context) {
    if (_loaded && _artists.isEmpty) {
      return const EmptyState(
        icon: Icons.person_rounded,
        title: 'No artists yet',
        message: 'Add your music from Home or Settings and your artists appear here.',
      );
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

class _SongsTab extends StatefulWidget {
  const _SongsTab();

  @override
  State<_SongsTab> createState() => _SongsTabState();
}

class _SongsTabState extends State<_SongsTab> with LibraryReloading<_SongsTab> {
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
      _letters = context.services.library.songIndex();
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

  void _loadPage(int page) {
    if (_pages.containsKey(page)) return;
    try {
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
      return const EmptyState(
        icon: Icons.music_note_rounded,
        title: 'No songs yet',
        message: 'Add your music from Home or Settings.',
      );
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
