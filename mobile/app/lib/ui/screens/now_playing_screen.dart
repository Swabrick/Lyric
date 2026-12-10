import 'dart:async';
import 'dart:math' as math;

import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../../core/lyrics_model.dart';
import '../../core/models.dart';
import '../../core/player_model.dart';
import '../extras.dart';
import '../nav.dart';
import '../queue_panel.dart';
import '../sheets.dart';
import '../sleep_sheet.dart';
import '../theme.dart';
import '../widgets.dart';

/// The full player. The page takes its colour from the cover. Top to bottom: the cover (large), the current lyric
/// line (tap it for the lyrics page), then one group: title, seek bar and transport, sitting just above the Up next
/// card. Swiping the cover, lyric or title area left or right changes song, as the buttons do. Sound controls are in
/// Settings only; the sleep timer is the clock beside the transport; the queue is the card at the bottom.
class NowPlayingScreen extends StatefulWidget {
  const NowPlayingScreen({super.key});

  @override
  State<NowPlayingScreen> createState() => _NowPlayingScreenState();
}

class _NowPlayingScreenState extends State<NowPlayingScreen> {
  /// Handle, the "Up next" line and one song, plus the card's margin below.
  static const double _peekHeight = 138;
  static const double _topBarHeight = 56;
  static const double _lyricZone = 62;
  static const double _groupHeight = 214;

  PlayerModel? _player;
  final DraggableScrollableController _drawer = DraggableScrollableController();
  String _lyricsPath = '';
  LyricsData _lyrics = LyricsData.none;

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    if (_player == null) {
      // A moving seek bar needs faster updates than the rest of the app while this screen is open.
      _player = context.services.player..setFastUpdates(true);
    }
  }

  @override
  void dispose() {
    _player?.setFastUpdates(false);
    _drawer.dispose();
    super.dispose();
  }

  LyricsData _lyricsFor(String path) {
    if (path != _lyricsPath) {
      _lyricsPath = path;
      _lyrics = context.services.player.lyricsFor(path);
    }
    return _lyrics;
  }

  void _closeQueue(double peekFraction) {
    if (_drawer.isAttached) {
      _drawer.animateTo(peekFraction, duration: const Duration(milliseconds: 260), curve: Curves.easeInCubic);
    }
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
        if (track == null) {
          return Scaffold(
            backgroundColor: Tk.bg,
            body: SafeArea(
              child: Column(
                children: const [
                  _TopBar(track: null),
                  Expanded(
                    child: EmptyState(
                      icon: Icons.music_note_rounded,
                      title: 'Nothing is playing',
                      message: 'Pick a song and it will show up here.',
                    ),
                  ),
                ],
              ),
            ),
          );
        }
        final lyrics = _lyricsFor(track.path);
        return Scaffold(
          backgroundColor: Tk.bg,
          body: AmbientBackground(
            artKey: track.artKey,
            path: track.path,
            child: SafeArea(
              bottom: false,
              child: LayoutBuilder(
                builder: (context, constraints) {
                  final height = constraints.maxHeight;
                  final width = constraints.maxWidth;
                  // The cover is as large as the width allows, but never so large that the lyric line, the group
                  // and the Up next card no longer fit.
                  final room = height - _topBarHeight - _lyricZone - _groupHeight - _peekHeight - Tk.m;
                  final artSize = math.max(150.0, math.min(width - 2 * Tk.margin, room));
                  final artBottom = _topBarHeight + Tk.s + artSize;
                  final peekFraction = (_peekHeight / height).clamp(0.05, 0.4);
                  // The drawer may rise until its top edge meets the lower edge of the cover, and no further.
                  final maxFraction = ((height - artBottom) / height).clamp(peekFraction + 0.08, 0.95);
                  return Stack(
                    children: [
                      Positioned.fill(
                        child: Column(
                          children: [
                            _TopBar(track: track),
                            Expanded(
                              child: SwipeSkip(
                                canNext: s.hasNext,
                                canPrevious: s.hasPrevious,
                                onNext: player.next,
                                onPrevious: player.previous,
                                child: Column(
                                  children: [
                                    const SizedBox(height: Tk.s),
                                    _Cover(track: track, size: artSize),
                                    Expanded(child: _LyricLine(lyrics: lyrics, positionMs: s.positionMs)),
                                    _TitleRow(track: track),
                                  ],
                                ),
                              ),
                            ),
                            _SeekBar(snapshot: s),
                            _Transport(snapshot: s),
                            const SizedBox(height: _peekHeight + 6),
                          ],
                        ),
                      ),
                      DraggableScrollableSheet(
                        controller: _drawer,
                        initialChildSize: peekFraction,
                        minChildSize: peekFraction,
                        maxChildSize: maxFraction,
                        snap: true,
                        builder: (context, scrollController) {
                          return Padding(
                            padding: const EdgeInsets.fromLTRB(Tk.m, 0, Tk.m, Tk.m),
                            child: DecoratedBox(
                              decoration: BoxDecoration(
                                color: Tk.surface1,
                                borderRadius: BorderRadius.circular(24),
                                border: Border.all(color: Tk.hairline),
                                boxShadow: const [BoxShadow(color: Color(0x80000000), blurRadius: 24, offset: Offset(0, -4))],
                              ),
                              child: ClipRRect(
                                borderRadius: BorderRadius.circular(24),
                                child: QueuePanel(
                                  scrollController: scrollController,
                                  onJumped: () => _closeQueue(peekFraction),
                                ),
                              ),
                            ),
                          );
                        },
                      ),
                    ],
                  );
                },
              ),
            ),
          ),
        );
      },
    );
  }
}

class _TopBar extends StatelessWidget {
  const _TopBar({required this.track});

  final Track? track;

  @override
  Widget build(BuildContext context) {
    return SizedBox(
      height: 56,
      child: Row(
        children: [
          IconButton(
            tooltip: 'Close',
            iconSize: 32,
            icon: const Icon(Icons.keyboard_arrow_down_rounded),
            onPressed: () => Navigator.of(context).pop(),
          ),
          const Expanded(child: Center(child: Text('NOW PLAYING', style: Tx.overline))),
          IconButton(
            tooltip: 'More',
            icon: const Icon(Icons.more_vert_rounded),
            onPressed: track == null ? null : () => showTrackMenu(context, track!),
          ),
        ],
      ),
    );
  }
}

/// The cover, large, with a soft shadow so it lifts off the tinted page. A new cover cross-fades in.
class _Cover extends StatelessWidget {
  const _Cover({required this.track, required this.size});

  final Track track;
  final double size;

  @override
  Widget build(BuildContext context) {
    return Container(
      width: size,
      height: size,
      decoration: BoxDecoration(
        borderRadius: BorderRadius.circular(20),
        boxShadow: const [BoxShadow(color: Color(0x66000000), blurRadius: 32, offset: Offset(0, 14))],
      ),
      child: AnimatedSwitcher(
        duration: const Duration(milliseconds: 260),
        child: ArtImage(key: ValueKey(track.path), artKey: track.artKey, path: track.path, size: size, radius: 20),
      ),
    );
  }
}

/// The current lyric, one line at a time, in the space between the cover and the title. Tapping it opens the lyrics
/// page. Songs without lyrics say so quietly, and the tap still works (the page explains).
class _LyricLine extends StatelessWidget {
  const _LyricLine({required this.lyrics, required this.positionMs});

  final LyricsData lyrics;
  final int positionMs;

  String get _text {
    if (!lyrics.found) return '';
    if (lyrics.synced) {
      final i = lyrics.indexAt(positionMs);
      if (i < 0) return '\u266A';
      final line = lyrics.lines[i].text.trim();
      return line.isEmpty ? '\u266A' : line;
    }
    return lyrics.lines.first.text.trim();
  }

  @override
  Widget build(BuildContext context) {
    final text = _text;
    final missing = !lyrics.found;
    return Semantics(
      button: true,
      label: missing ? 'Lyrics. No lyrics for this song' : 'Lyrics. $text. Opens the lyrics page',
      excludeSemantics: true,
      child: GestureDetector(
        behavior: HitTestBehavior.opaque,
        onTap: () => openLyrics(context),
        child: Container(
          width: double.infinity,
          constraints: const BoxConstraints(minHeight: 48),
          padding: const EdgeInsets.symmetric(horizontal: Tk.margin + 4, vertical: Tk.s),
          alignment: Alignment.centerLeft,
          child: AnimatedSwitcher(
            duration: MediaQuery.disableAnimationsOf(context) ? Duration.zero : const Duration(milliseconds: 320),
            transitionBuilder: (child, animation) => FadeTransition(
              opacity: animation,
              child: SlideTransition(
                position: Tween<Offset>(begin: const Offset(0, 0.25), end: Offset.zero).animate(animation),
                child: child,
              ),
            ),
            layoutBuilder: (current, previous) => Stack(
              alignment: Alignment.centerLeft,
              children: [...previous, ?current],
            ),
            child: Text(
              missing ? 'No lyrics for this song' : text,
              key: ValueKey(missing ? 'none' : text),
              maxLines: 2,
              overflow: TextOverflow.ellipsis,
              style: Tx.bodyL.copyWith(
                fontSize: missing ? 14 : 17,
                height: 1.25,
                fontWeight: missing ? FontWeight.w400 : FontWeight.w700,
                color: missing ? Tk.textTertiary : Tk.textPrimary,
              ),
            ),
          ),
        ),
      ),
    );
  }
}

class _TitleRow extends StatelessWidget {
  const _TitleRow({required this.track});

  final Track track;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.fromLTRB(Tk.margin + 4, 0, Tk.s, 0),
      child: Row(
        children: [
          Expanded(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                SizedBox(
                  height: 28,
                  child: Align(
                    alignment: Alignment.centerLeft,
                    child: MarqueeText(track.title, style: Tx.titleM.copyWith(fontSize: 20, fontWeight: FontWeight.w700)),
                  ),
                ),
                GestureDetector(
                  onTap: track.artist.isEmpty
                      ? null
                      : () {
                          Navigator.of(context).pop();
                          openArtist(context, track.artist, coverPath: track.path);
                        },
                  child: Padding(
                    padding: const EdgeInsets.only(top: 1),
                    child: Text(
                      track.displayArtist,
                      maxLines: 1,
                      overflow: TextOverflow.ellipsis,
                      style: Tx.bodyL.copyWith(fontSize: 15),
                    ),
                  ),
                ),
              ],
            ),
          ),
          IconButton(
            tooltip: track.liked ? 'Remove from Liked songs' : 'Add to Liked songs',
            iconSize: 26,
            icon: Icon(
              track.liked ? Icons.favorite_rounded : Icons.favorite_border_rounded,
              color: track.liked ? Tk.accent : Tk.textSecondary,
            ),
            onPressed: () => likeWithUndo(context, track),
          ),
        ],
      ),
    );
  }
}

class _SeekBar extends StatefulWidget {
  const _SeekBar({required this.snapshot});

  final PlayerSnapshot snapshot;

  @override
  State<_SeekBar> createState() => _SeekBarState();
}

class _SeekBarState extends State<_SeekBar> {
  double? _drag;

  @override
  Widget build(BuildContext context) {
    final s = widget.snapshot;
    final duration = s.durationMs;
    final value = _drag ?? s.progress;
    final shownMs = _drag != null ? (_drag! * duration).round() : s.positionMs;
    return Padding(
      padding: const EdgeInsets.fromLTRB(Tk.l, Tk.xs, Tk.l, 0),
      child: Column(
        children: [
          SizedBox(
            height: 28,
            child: SliderTheme(
              data: SliderTheme.of(context).copyWith(
                trackHeight: 2.5,
                activeTrackColor: Tk.accent,
                inactiveTrackColor: Tk.seekRail,
                thumbColor: Tk.accent,
                overlayColor: const Color(0x22EBECF4),
                thumbShape: const RoundSliderThumbShape(enabledThumbRadius: 5),
                overlayShape: const RoundSliderOverlayShape(overlayRadius: 14),
                trackShape: const RoundedRectSliderTrackShape(),
              ),
              child: Slider(
                value: value.clamp(0.0, 1.0),
                onChangeStart: duration <= 0 ? null : (v) => setState(() => _drag = v),
                onChanged: duration <= 0 ? null : (v) => setState(() => _drag = v),
                onChangeEnd: duration <= 0
                    ? null
                    : (v) {
                        context.services.player.seekTo((v * duration).round());
                        setState(() => _drag = null);
                      },
              ),
            ),
          ),
          Padding(
            padding: const EdgeInsets.symmetric(horizontal: Tk.l),
            child: Row(
              mainAxisAlignment: MainAxisAlignment.spaceBetween,
              children: [
                Text(formatClock(shownMs), style: Tx.meta.copyWith(fontSize: 11.5, fontFeatures: Tx.tabular)),
                Text(formatClock(duration), style: Tx.meta.copyWith(fontSize: 11.5, fontFeatures: Tx.tabular)),
              ],
            ),
          ),
        ],
      ),
    );
  }
}

/// A toggle (shuffle): lit and marked with a dot when on, so its state is clear at a glance.
class _ToggleButton extends StatelessWidget {
  const _ToggleButton({required this.icon, required this.active, required this.tooltip, required this.onPressed});

  final IconData icon;
  final bool active;
  final String tooltip;
  final VoidCallback onPressed;

  @override
  Widget build(BuildContext context) {
    return SizedBox(
      width: 48,
      height: 52,
      child: Stack(
        alignment: Alignment.center,
        children: [
          IconButton(
            tooltip: tooltip,
            iconSize: 23,
            icon: Icon(icon, color: active ? Tk.accent : Tk.textSecondary),
            onPressed: onPressed,
          ),
          Positioned(
            bottom: 5,
            child: Container(
              width: 4,
              height: 4,
              decoration: BoxDecoration(color: active ? Tk.accent : Colors.transparent, shape: BoxShape.circle),
            ),
          ),
        ],
      ),
    );
  }
}

class _Transport extends StatelessWidget {
  const _Transport({required this.snapshot});

  final PlayerSnapshot snapshot;

  @override
  Widget build(BuildContext context) {
    final player = context.services.player;
    final s = snapshot;
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: Tk.m),
      child: Row(
        mainAxisAlignment: MainAxisAlignment.spaceBetween,
        children: [
          _ToggleButton(
            icon: Icons.shuffle_rounded,
            active: s.shuffle,
            tooltip: s.shuffle ? 'Shuffle on' : 'Shuffle off',
            onPressed: player.toggleShuffle,
          ),
          IconButton(
            tooltip: 'Previous',
            iconSize: 34,
            icon: const Icon(Icons.skip_previous_rounded),
            onPressed: player.previous,
          ),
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
                width: 60,
                height: 60,
                child: Icon(s.isPlaying ? Icons.pause_rounded : Icons.play_arrow_rounded, size: 34, color: Tk.onAccent),
              ),
            ),
          ),
          IconButton(
            tooltip: 'Next',
            iconSize: 34,
            icon: const Icon(Icons.skip_next_rounded),
            onPressed: s.hasNext ? player.next : null,
          ),
          const _TimerButton(),
        ],
      ),
    );
  }
}

/// The sleep timer: a clock at the right end of the transport. Lit, with a dot, while a timer is running.
class _TimerButton extends StatefulWidget {
  const _TimerButton();

  @override
  State<_TimerButton> createState() => _TimerButtonState();
}

class _TimerButtonState extends State<_TimerButton> {
  SleepInfo _sleep = const SleepInfo();
  Timer? _timer;
  bool _started = false;

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    if (!_started) {
      _started = true;
      _refresh();
      _timer = Timer.periodic(const Duration(seconds: 2), (_) => _refresh());
    }
  }

  @override
  void dispose() {
    _timer?.cancel();
    super.dispose();
  }

  void _refresh() {
    if (!mounted) return;
    final info = context.services.player.sleepInfo();
    if (info.active != _sleep.active || info.remainingSeconds != _sleep.remainingSeconds) {
      setState(() => _sleep = info);
    }
  }

  @override
  Widget build(BuildContext context) {
    return SizedBox(
      width: 48,
      height: 52,
      child: Stack(
        alignment: Alignment.center,
        children: [
          IconButton(
            tooltip: _sleep.active ? 'Sleep timer, ${_sleep.label}' : 'Sleep timer',
            iconSize: 23,
            icon: Icon(
              _sleep.active ? Icons.timer_rounded : Icons.timer_outlined,
              color: _sleep.active ? Tk.accent : Tk.textSecondary,
            ),
            onPressed: () async {
              await showSleepSheet(context);
              _refresh();
            },
          ),
          Positioned(
            bottom: 5,
            child: Container(
              width: 4,
              height: 4,
              decoration: BoxDecoration(color: _sleep.active ? Tk.accent : Colors.transparent, shape: BoxShape.circle),
            ),
          ),
        ],
      ),
    );
  }
}
