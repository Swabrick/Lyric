import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../../core/lyrics_model.dart';
import '../../core/models.dart';
import '../extras.dart';
import '../theme.dart';
import '../widgets.dart';

/// The lyrics of the playing song. Synced lyrics follow the music (tap a line to jump there); lyrics without
/// timing are shown as plain text.
class LyricsScreen extends StatefulWidget {
  const LyricsScreen({super.key});

  @override
  State<LyricsScreen> createState() => _LyricsScreenState();
}

class _LyricsScreenState extends State<LyricsScreen> {
  LyricsData _lyrics = LyricsData.none;
  String _loadedFor = '';
  List<GlobalKey> _keys = const [];
  int _index = -1;
  bool _following = true;
  final ScrollController _scroll = ScrollController();

  @override
  void dispose() {
    _scroll.dispose();
    super.dispose();
  }

  void _load(String path) {
    _loadedFor = path;
    _lyrics = context.services.player.lyricsFor(path);
    _keys = List<GlobalKey>.generate(_lyrics.lines.length, (_) => GlobalKey());
    _index = -1;
    _following = true;
    if (_scroll.hasClients) _scroll.jumpTo(0);
  }

  void _scrollToCurrent({bool animate = true}) {
    if (_index < 0 || _index >= _keys.length) return;
    final target = _keys[_index].currentContext;
    if (target == null) return;
    final reduceMotion = MediaQuery.disableAnimationsOf(context);
    Scrollable.ensureVisible(
      target,
      alignment: 0.36,
      duration: (animate && !reduceMotion) ? const Duration(milliseconds: 380) : Duration.zero,
      curve: Curves.easeOutCubic,
    );
  }

  @override
  Widget build(BuildContext context) {
    final player = context.services.player;
    return StreamBuilder<PlayerSnapshot>(
      stream: player.snapshots,
      initialData: player.latest,
      builder: (context, snap) {
        final s = snap.data ?? const PlayerSnapshot();
        final track = s.track;
        if (track != null && track.path != _loadedFor) _load(track.path);
        if (track == null) _lyrics = LyricsData.none;

        final index = _lyrics.indexAt(s.positionMs);
        if (index != _index) {
          _index = index;
          if (_following) {
            WidgetsBinding.instance.addPostFrameCallback((_) {
              if (mounted) _scrollToCurrent();
            });
          }
        }

        return Scaffold(
          backgroundColor: Tk.bg,
          body: AmbientBackground(
            artKey: track?.artKey ?? '',
            path: track?.path ?? '',
            child: SafeArea(
              child: Column(
                children: [
                  _Header(track: track, source: _lyrics.found ? _lyrics.sourceLabel : ''),
                  const _ModeRow(),
                  Expanded(child: _body(s)),
                  _Controls(snapshot: s),
                ],
              ),
            ),
          ),
          floatingActionButton: _lyrics.synced && !_following && _index >= 0
              ? FloatingActionButton.extended(
                  onPressed: () {
                    setState(() => _following = true);
                    _scrollToCurrent();
                  },
                  backgroundColor: Tk.surface3,
                  foregroundColor: Tk.textPrimary,
                  icon: const Icon(Icons.my_location_rounded, size: 20),
                  label: const Text('Jump to current'),
                )
              : null,
        );
      },
    );
  }

  Widget _body(PlayerSnapshot s) {
    if (s.track == null) {
      return const EmptyState(
        icon: Icons.lyrics_outlined,
        title: 'Nothing is playing',
        message: 'Play a song and its lyrics will appear here.',
      );
    }
    if (!_lyrics.found) {
      return const EmptyState(
        icon: Icons.lyrics_outlined,
        title: 'No lyrics for this song',
        message: 'Lyric shows lyrics saved inside the song file, or in a .lrc file with the same name next to it. '
            'Nothing is looked up online.',
      );
    }
    final lines = _lyrics.lines;
    return NotificationListener<ScrollNotification>(
      onNotification: (n) {
        // A finger on the lyrics means "let me read": stop following until the user asks to jump back.
        if (n is ScrollStartNotification && n.dragDetails != null && _following && _lyrics.synced) {
          setState(() => _following = false);
        }
        return false;
      },
      child: SingleChildScrollView(
        controller: _scroll,
        padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.xl, Tk.margin, 200),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            if (!_lyrics.synced)
              const Padding(
                padding: EdgeInsets.only(bottom: Tk.l),
                child: Text('THESE LYRICS ARE NOT TIMED', style: Tx.overline),
              ),
            for (var i = 0; i < lines.length; i++)
              _Line(
                key: _keys[i],
                text: lines[i].text,
                state: !_lyrics.synced
                    ? _LineState.plain
                    : (i == _index ? _LineState.current : (i < _index ? _LineState.past : _LineState.upcoming)),
                onTap: _lyrics.synced && lines[i].timeMs >= 0
                    ? () {
                        context.services.player.seekTo(lines[i].timeMs);
                        setState(() => _following = true);
                      }
                    : null,
              ),
          ],
        ),
      ),
    );
  }
}

enum _LineState { plain, past, current, upcoming }

class _Line extends StatelessWidget {
  const _Line({super.key, required this.text, required this.state, this.onTap});

  final String text;
  final _LineState state;
  final VoidCallback? onTap;

  @override
  Widget build(BuildContext context) {
    final style = switch (state) {
      _LineState.current => Tx.titleL.copyWith(fontSize: 28, height: 1.3, color: Tk.textPrimary),
      _LineState.past => Tx.titleM.copyWith(fontSize: 24, height: 1.3, color: Tk.textTertiary),
      _LineState.upcoming => Tx.titleM.copyWith(fontSize: 24, height: 1.3, color: Tk.textSecondary),
      _LineState.plain => Tx.bodyL.copyWith(fontSize: 18, height: 1.6, color: Tk.textPrimary),
    };
    return InkWell(
      onTap: onTap,
      borderRadius: BorderRadius.circular(8),
      child: Padding(
        padding: EdgeInsets.symmetric(vertical: state == _LineState.plain ? 2 : 9),
        child: AnimatedDefaultTextStyle(
          style: style,
          duration: const Duration(milliseconds: 250),
          child: Text(text.isEmpty ? '♪' : text),
        ),
      ),
    );
  }
}

/// How the lyrics are shown (S-37). Classic is what exists; the other three are coming soon.
class _ModeRow extends StatelessWidget {
  const _ModeRow();

  @override
  Widget build(BuildContext context) {
    return SizedBox(
      height: 44,
      child: ListView(
        scrollDirection: Axis.horizontal,
        padding: const EdgeInsets.symmetric(horizontal: Tk.margin, vertical: 4),
        children: [
          for (final mode in const ['Classic', 'Focus', 'Words', 'Immersive']) ...[
            Segment(
              label: mode == 'Classic' ? mode : '$mode · soon',
              selected: mode == 'Classic',
              onTap: () {
                if (mode != 'Classic') showComingSoon(context, '$mode lyrics');
              },
            ),
            const SizedBox(width: Tk.s),
          ],
        ],
      ),
    );
  }
}

class _Header extends StatelessWidget {
  const _Header({required this.track, required this.source});

  final Track? track;
  final String source;

  @override
  Widget build(BuildContext context) {
    return SizedBox(
      height: 64,
      child: Row(
        children: [
          IconButton(
            tooltip: 'Close',
            iconSize: 32,
            icon: const Icon(Icons.keyboard_arrow_down_rounded),
            onPressed: () => Navigator.of(context).pop(),
          ),
          Expanded(
            child: Column(
              mainAxisAlignment: MainAxisAlignment.center,
              children: [
                Text(
                  track?.title ?? 'Lyrics',
                  maxLines: 1,
                  overflow: TextOverflow.ellipsis,
                  style: Tx.body.copyWith(fontSize: 16),
                ),
                if (track != null)
                  Text(
                    source.isEmpty ? track!.displayArtist : '${track!.displayArtist} · $source',
                    maxLines: 1,
                    overflow: TextOverflow.ellipsis,
                    style: Tx.meta,
                  ),
              ],
            ),
          ),
          const SizedBox(width: 48),
        ],
      ),
    );
  }
}

class _Controls extends StatelessWidget {
  const _Controls({required this.snapshot});

  final PlayerSnapshot snapshot;

  @override
  Widget build(BuildContext context) {
    final player = context.services.player;
    final s = snapshot;
    return Container(
      padding: const EdgeInsets.fromLTRB(Tk.xl, Tk.s, Tk.xl, Tk.m),
      decoration: const BoxDecoration(color: Tk.bg, border: Border(top: BorderSide(color: Tk.hairline))),
      child: Column(
        mainAxisSize: MainAxisSize.min,
        children: [
          ClipRRect(
            borderRadius: BorderRadius.circular(2),
            child: LinearProgressIndicator(value: s.progress, minHeight: 3, backgroundColor: Tk.track, color: Tk.accent),
          ),
          Row(
            mainAxisAlignment: MainAxisAlignment.center,
            children: [
              IconButton(iconSize: 34, icon: const Icon(Icons.skip_previous_rounded), onPressed: player.previous),
              const SizedBox(width: Tk.m),
              Material(
                color: Tk.accent,
                shape: const CircleBorder(),
                child: InkWell(
                  customBorder: const CircleBorder(),
                  onTap: () {
                    final error = player.togglePlay();
                    if (error != null) showToast(context, error);
                  },
                  child: SizedBox(
                    width: 56,
                    height: 56,
                    child: Icon(s.isPlaying ? Icons.pause_rounded : Icons.play_arrow_rounded, size: 32, color: Tk.onAccent),
                  ),
                ),
              ),
              const SizedBox(width: Tk.m),
              IconButton(
                iconSize: 34,
                icon: const Icon(Icons.skip_next_rounded),
                onPressed: s.hasNext ? player.next : null,
              ),
            ],
          ),
        ],
      ),
    );
  }
}
