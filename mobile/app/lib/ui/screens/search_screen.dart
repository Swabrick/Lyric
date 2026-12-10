import 'dart:async';

import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../../core/library_api.dart';
import '../../core/models.dart';
import '../nav.dart';
import '../sheets.dart';
import '../extras.dart';
import '../mini_player.dart';
import '../theme.dart';
import '../widgets.dart';

enum _Filter { all, songs, albums, artists, playlists }

/// Search (S-08): a full-screen layer over the tabs. Searches the music on the phone; online results will join
/// the same list when an online source exists.
class SearchScreen extends StatefulWidget {
  const SearchScreen({super.key});

  @override
  State<SearchScreen> createState() => _SearchScreenState();
}

class _SearchScreenState extends State<SearchScreen> with LibraryReloading<SearchScreen> {
  final TextEditingController _controller = TextEditingController();
  final FocusNode _focus = FocusNode();
  Timer? _debounce;
  String _query = '';
  _Filter _filter = _Filter.all;
  SearchResults? _results;
  List<String> _recents = const [];

  /// Puts the cursor in the search field (the tab bar's Discover button does this).
  @override
  void dispose() {
    _debounce?.cancel();
    _controller.dispose();
    _focus.dispose();
    super.dispose();
  }

  @override
  void reload() {
    final library = context.services.library;
    try {
      setState(() {
        _recents = library.recentSearches();
        if (_query.trim().isNotEmpty) _results = library.search(_query.trim());
      });
    } on LibraryException catch (e) {
      showToast(context, e.message);
    }
  }

  void _onChanged(String text) {
    _query = text;
    _debounce?.cancel();
    _debounce = Timer(const Duration(milliseconds: 150), _runSearch);
    setState(() {});
  }

  void _runSearch() {
    if (!mounted) return;
    final q = _query.trim();
    try {
      setState(() => _results = q.isEmpty ? null : context.services.library.search(q));
    } on LibraryException catch (e) {
      showToast(context, e.message);
    }
  }

  void _remember() {
    final q = _query.trim();
    if (q.isEmpty) return;
    try {
      context.services.library.recordSearch(q);
      setState(() => _recents = context.services.library.recentSearches());
    } on LibraryException {
      // Remembering a search is a convenience: a failure is not worth a message.
    }
  }

  void _useRecent(String text) {
    _controller.text = text;
    _controller.selection = TextSelection.collapsed(offset: text.length);
    _onChanged(text);
    _runSearch();
  }

  void _clear() {
    _controller.clear();
    _onChanged('');
  }

  void _playSong(List<Track> list, Track track) {
    _remember();
    final error = context.services.player.playTracks(list, track);
    if (error != null) showToast(context, error);
  }

  bool _show(_Filter f) => _filter == _Filter.all || _filter == f;

  List<Widget> _resultWidgets(SearchResults r) {
    final out = <Widget>[];
    if (_show(_Filter.songs) && r.tracks.isNotEmpty) {
      out.add(const SectionHeader('Songs'));
      for (final t in r.tracks) {
        out.add(TrackTile(
          key: ValueKey('s-${t.path}'),
          track: t,
          onTap: () => _playSong(r.tracks, t),
          onMenu: () => showTrackMenu(context, t),
        ));
      }
    }
    if (_show(_Filter.albums) && r.albums.isNotEmpty) {
      out.add(const SectionHeader('Albums'));
      for (final a in r.albums) {
        out.add(EntityRow(
          artKey: a.artKey,
          path: a.coverPath,
          title: a.displayAlbum,
          subtitle: '${a.displayArtist} · ${songCount(a.trackCount)}',
          icon: Icons.album_rounded,
          onTap: () {
            _remember();
            openAlbum(context, album: a.album, artist: a.artist, coverPath: a.coverPath);
          },
        ));
      }
    }
    if (_show(_Filter.artists) && r.artists.isNotEmpty) {
      out.add(const SectionHeader('Artists'));
      for (final a in r.artists) {
        out.add(EntityRow(
          artKey: a.artKey,
          path: a.coverPath,
          title: a.displayName,
          subtitle: songCount(a.trackCount),
          circle: true,
          icon: Icons.person_rounded,
          onTap: () {
            _remember();
            openArtist(context, a.name, coverPath: a.coverPath);
          },
        ));
      }
    }
    if (_show(_Filter.playlists) && r.playlists.isNotEmpty) {
      out.add(const SectionHeader('Playlists'));
      for (final p in r.playlists) {
        out.add(EntityRow(
          artKey: p.artKey,
          path: p.coverPath,
          title: p.name,
          subtitle: songCount(p.trackCount),
          icon: Icons.queue_music_rounded,
          onTap: () {
            _remember();
            openPlaylist(context, p);
          },
        ));
      }
    }
    return out;
  }

  Widget _body() {
    final results = _results;
    if (_query.trim().isEmpty) {
      if (_recents.isEmpty) {
        return const EmptyState(
          icon: Icons.search_rounded,
          title: 'Search your music',
          message: 'Songs, albums, artists and playlists. Accents and capitals do not matter.',
        );
      }
      return ListView(
        padding: const EdgeInsets.only(bottom: kDetailInset),
        children: [
          SectionHeader(
            'Recent searches',
            actionLabel: 'Clear',
            onAction: () {
              context.services.library.clearSearches();
              setState(() => _recents = const []);
            },
          ),
          for (final text in _recents)
            InkWell(
              onTap: () => _useRecent(text),
              child: SizedBox(
                height: 52,
                child: Padding(
                  padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
                  child: Row(
                    children: [
                      const Icon(Icons.history_rounded, color: Tk.textTertiary, size: 22),
                      const SizedBox(width: Tk.l),
                      Expanded(child: Text(text, style: Tx.body)),
                      const Icon(Icons.north_west_rounded, color: Tk.textTertiary, size: 18),
                    ],
                  ),
                ),
              ),
            ),
        ],
      );
    }
    if (results == null) return const SizedBox.shrink();
    final widgets = _resultWidgets(results);
    if (widgets.isEmpty) {
      return EmptyState(
        icon: Icons.search_off_rounded,
        title: 'No results',
        message: 'Nothing matches "${_query.trim()}". Try a different spelling.',
      );
    }
    return ListView(
      padding: const EdgeInsets.only(bottom: kDetailInset),
      children: [
        ...widgets,
        const SizedBox(height: Tk.xl),
        const ListTile(
          leading: Icon(Icons.public_rounded, color: Tk.textTertiary),
          title: Text('Online results', style: Tx.body),
          subtitle: Text('Songs and albums from online will appear here', style: Tx.meta),
          trailing: ComingSoonPill(compact: true),
        ),
      ],
    );
  }

  @override
  Widget build(BuildContext context) {
    return DetailScaffold(
      child: Scaffold(
      backgroundColor: Tk.bg,
      body: SafeArea(
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Padding(
              padding: const EdgeInsets.fromLTRB(Tk.xs, Tk.s, Tk.margin, Tk.m),
              child: Row(
                children: [
                  IconButton(
                    tooltip: 'Back',
                    icon: const Icon(Icons.arrow_back_rounded),
                    onPressed: () => Navigator.of(context).pop(),
                  ),
                  Expanded(
                    child: TextField(
                      controller: _controller,
                      focusNode: _focus,
                      autofocus: true,
                      textInputAction: TextInputAction.search,
                      style: Tx.body.copyWith(fontSize: 16),
                      onChanged: _onChanged,
                      onSubmitted: (_) => _remember(),
                      decoration: InputDecoration(
                        hintText: 'Songs, albums, artists',
                        prefixIcon: const Icon(Icons.search_rounded, color: Tk.textTertiary),
                        suffixIcon: _query.isEmpty
                            ? null
                            : IconButton(
                                tooltip: 'Clear',
                                icon: const Icon(Icons.close_rounded, color: Tk.textTertiary),
                                onPressed: _clear,
                              ),
                        contentPadding: const EdgeInsets.symmetric(vertical: 14),
                        border: OutlineInputBorder(borderRadius: BorderRadius.circular(28), borderSide: BorderSide.none),
                      ),
                    ),
                  ),
                ],
              ),
            ),
            if (_query.trim().isNotEmpty)
              SizedBox(
                height: 56,
                child: ListView(
                  scrollDirection: Axis.horizontal,
                  padding: const EdgeInsets.symmetric(horizontal: Tk.margin, vertical: Tk.m),
                  children: [
                    for (final f in _Filter.values) ...[
                      Segment(
                        label: switch (f) {
                          _Filter.all => 'All',
                          _Filter.songs => 'Songs',
                          _Filter.albums => 'Albums',
                          _Filter.artists => 'Artists',
                          _Filter.playlists => 'Playlists',
                        },
                        selected: _filter == f,
                        onTap: () => setState(() => _filter = f),
                      ),
                      const SizedBox(width: Tk.s),
                    ],
                  ],
                ),
              ),
            Expanded(child: _body()),
          ],
        ),
      ),
      ),
    );
  }
}
