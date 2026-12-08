import 'dart:async';

import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../../core/library_api.dart';
import '../../core/models.dart';
import '../sheets.dart';
import '../theme.dart';
import '../widgets.dart';
import 'music_access.dart';

/// Home: a shuffle button for the whole library and shelves built from what you play and add.
class HomeScreen extends StatefulWidget {
  const HomeScreen({super.key, required this.onOpenSettings});

  final VoidCallback onOpenSettings;

  @override
  State<HomeScreen> createState() => _HomeScreenState();
}

class _HomeScreenState extends State<HomeScreen> with LibraryReloading<HomeScreen> {
  HomeShelves? _shelves;
  int _songs = 0;
  StreamSubscription<(String?, bool)>? _playing;
  String? _lastPath;

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    // "Recently played" follows the music: reload when a different song starts (the quick picks stay put).
    _playing ??= context.services.player.nowPlaying.listen((now) {
      if (now.$1 != _lastPath) {
        _lastPath = now.$1;
        if (mounted && _shelves != null) _loadShelves(keepRandom: true);
      }
    });
  }

  @override
  void dispose() {
    _playing?.cancel();
    super.dispose();
  }

  @override
  void reload() => _loadShelves(keepRandom: false);

  void _loadShelves({required bool keepRandom}) {
    final library = context.services.library;
    try {
      final songs = library.counts().songs;
      final fresh = songs == 0 ? null : library.home();
      setState(() {
        _songs = songs;
        if (fresh == null) {
          _shelves = null;
        } else if (keepRandom && _shelves != null) {
          _shelves = HomeShelves(
            recentlyAdded: fresh.recentlyAdded,
            recentlyPlayed: fresh.recentlyPlayed,
            mostPlayed: fresh.mostPlayed,
            random: _shelves!.random,
          );
        } else {
          _shelves = fresh;
        }
      });
    } on LibraryException catch (e) {
      showToast(context, e.message);
    }
  }

  String get _greeting {
    final hour = DateTime.now().hour;
    if (hour < 5) return 'Late night';
    if (hour < 12) return 'Good morning';
    if (hour < 18) return 'Good afternoon';
    return 'Good evening';
  }

  void _play(List<Track> list, Track track) {
    final error = context.services.player.playTracks(list, track);
    if (error != null) showToast(context, error);
  }

  Widget _shelf(String title, List<Track> tracks) {
    if (tracks.isEmpty) return const SizedBox.shrink();
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        SectionHeader(title),
        SizedBox(
          height: 206,
          child: ListView.separated(
            scrollDirection: Axis.horizontal,
            padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
            itemCount: tracks.length,
            separatorBuilder: (context, i) => const SizedBox(width: Tk.l),
            itemBuilder: (context, i) {
              final t = tracks[i];
              return GestureDetector(
                onLongPress: () => showTrackMenu(context, t),
                child: CoverCard(
                  artKey: t.artKey,
                  path: t.path,
                  title: t.title,
                  subtitle: t.displayArtist,
                  onTap: () => _play(tracks, t),
                ),
              );
            },
          ),
        ),
      ],
    );
  }

  @override
  Widget build(BuildContext context) {
    final shelves = _shelves;
    return RefreshIndicator(
      onRefresh: () async => _loadShelves(keepRandom: false),
      child: CustomScrollView(
        physics: const AlwaysScrollableScrollPhysics(),
        slivers: [
          SliverToBoxAdapter(
            child: SafeArea(
              bottom: false,
              child: Padding(
                padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.m, Tk.s, 0),
                child: Row(
                  children: [
                    const Expanded(child: Text('L Y R I C', style: Tx.overline)),
                    StreamBuilder<bool>(
                      stream: context.services.player.privateChanges,
                      initialData: context.services.player.privateSession,
                      builder: (context, snap) => snap.data == true
                          ? Padding(
                              padding: const EdgeInsets.only(right: Tk.s),
                              child: Chip(
                                avatar: const Icon(Icons.visibility_off_outlined, size: 16, color: Tk.accent),
                                label: Text('Private session', style: Tx.label.copyWith(color: Tk.accent)),
                                backgroundColor: Tk.surface2,
                                side: const BorderSide(color: Tk.hairline),
                                visualDensity: VisualDensity.compact,
                              ),
                            )
                          : const SizedBox.shrink(),
                    ),
                    IconButton(
                      tooltip: 'Settings',
                      icon: const Icon(Icons.settings_outlined, color: Tk.textSecondary),
                      onPressed: widget.onOpenSettings,
                    ),
                  ],
                ),
              ),
            ),
          ),
          SliverToBoxAdapter(
            child: Padding(
              padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.s, Tk.margin, Tk.xl),
              child: Text(_greeting, style: Tx.display.copyWith(fontSize: 34, height: 1.15)),
            ),
          ),
          if (shelves == null)
            const SliverToBoxAdapter(
              child: Padding(padding: EdgeInsets.symmetric(horizontal: Tk.margin), child: MusicAccessPanel()),
            )
          else ...[
            SliverToBoxAdapter(child: _HeroCard(songs: _songs)),
            SliverToBoxAdapter(child: _shelf('Recently played', shelves.recentlyPlayed)),
            SliverToBoxAdapter(child: _shelf('Recently added', shelves.recentlyAdded)),
            SliverToBoxAdapter(child: _shelf('Quick picks', shelves.random)),
            SliverToBoxAdapter(
              child: _shelf('Most played', shelves.mostPlayed.where((t) => t.playCount > 0).toList()),
            ),
          ],
          const SliverToBoxAdapter(child: SizedBox(height: kShellInset)),
        ],
      ),
    );
  }
}

class _HeroCard extends StatelessWidget {
  const _HeroCard({required this.songs});

  final int songs;

  @override
  Widget build(BuildContext context) {
    final player = context.services.player;
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
      child: Container(
        padding: const EdgeInsets.all(Tk.xl),
        decoration: BoxDecoration(
          borderRadius: BorderRadius.circular(24),
          border: Border.all(color: Tk.hairline),
          gradient: const LinearGradient(
            begin: Alignment.topLeft,
            end: Alignment.bottomRight,
            colors: [Color(0xFF2A2F44), Color(0xFF0D0F12)],
          ),
        ),
        child: Row(
          children: [
            Expanded(
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  const Text('YOUR LIBRARY', style: Tx.overline),
                  const SizedBox(height: Tk.s),
                  Text('Shuffle all', style: Tx.titleL.copyWith(fontSize: 26)),
                  const SizedBox(height: 2),
                  Text(songCount(songs), style: Tx.meta),
                ],
              ),
            ),
            Material(
              color: Tk.accent,
              shape: const CircleBorder(),
              child: InkWell(
                customBorder: const CircleBorder(),
                onTap: () {
                  final error = player.shuffleLibrary();
                  if (error != null) showToast(context, error);
                },
                child: const SizedBox(
                  width: 60,
                  height: 60,
                  child: Icon(Icons.shuffle_rounded, color: Tk.onAccent, size: 28),
                ),
              ),
            ),
          ],
        ),
      ),
    );
  }
}
