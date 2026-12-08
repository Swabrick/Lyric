import 'dart:async';
import 'dart:math' as math;

import 'package:flutter/material.dart';

import '../../app/services.dart';
import '../../core/lyrics_model.dart';
import '../../core/models.dart';
import '../../core/player_model.dart';
import '../nav.dart';
import '../queue_panel.dart';
import '../sheets.dart';
import '../sleep_sheet.dart';
import '../sound_sheet.dart';
import '../theme.dart';
import '../widgets.dart';
import 'lyrics_screen.dart';

/// The full player: cover, title, seek bar, transport, tools, and the queue as a drawer you pull up from the bottom.
class NowPlayingScreen extends StatefulWidget {
  const NowPlayingScreen({super.key});

  @override
  State<NowPlayingScreen> createState() => _NowPlayingScreenState();
}

class _NowPlayingScreenState extends State<NowPlayingScreen> {
  static const double _peekHeight = 124;
  static const double _openFraction = 0.94;

  PlayerModel? _player;
  final DraggableScrollableController _drawer = DraggableScrollableController();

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

  void _openQueue() {
    if (_drawer.isAttached) {
      _drawer.animateTo(_openFraction, duration: const Duration(milliseconds: 300), curve: Curves.easeOutCubic);
    }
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
        return Scaffold(
          backgroundColor: Tk.bg,
          body: SafeArea(
            bottom: false,
            child: track == null
                ? Column(
                    children: [
                      const _TopBar(track: null),
                      const Expanded(
                        child: EmptyState(
                          icon: Icons.music_note_rounded,
                          title: 'Nothing is playing',
                          message: 'Pick a song from your library and it will show up here.',
                        ),
                      ),
                    ],
                  )
                : LayoutBuilder(
                    builder: (context, constraints) {
                      final peekFraction = (_peekHeight / constraints.maxHeight).clamp(0.05, 0.4);
                      final room = constraints.maxHeight - _peekHeight;
                      final artSize = math.max(160.0, math.min(constraints.maxWidth - 76, room * 0.36));
                      return Stack(
                        children: [
                          Positioned.fill(
                            child: SingleChildScrollView(
                              padding: const EdgeInsets.only(bottom: _peekHeight + Tk.m),
                              child: Column(
                                children: [
                                  _TopBar(track: track),
                                  const SizedBox(height: Tk.s),
                                  ArtImage(artKey: track.artKey, path: track.path, size: artSize, radius: 24),
                                  const SizedBox(height: Tk.xl),
                                  _TitleRow(track: track),
                                  _SeekBar(snapshot: s),
                                  const SizedBox(height: Tk.s),
                                  _Transport(snapshot: s),
                                  const SizedBox(height: Tk.s),
                                  _ToolsRow(onOpenQueue: _openQueue),
                                ],
                              ),
                            ),
                          ),
                          DraggableScrollableSheet(
                            controller: _drawer,
                            initialChildSize: peekFraction,
                            minChildSize: peekFraction,
                            maxChildSize: _openFraction,
                            snap: true,
                            builder: (context, scrollController) {
                              return DecoratedBox(
                                decoration: const BoxDecoration(
                                  color: Tk.surface2,
                                  borderRadius: BorderRadius.vertical(top: Radius.circular(28)),
                                  border: Border(top: BorderSide(color: Tk.hairline)),
                                  boxShadow: [BoxShadow(color: Color(0x99000000), blurRadius: 24, offset: Offset(0, -6))],
                                ),
                                child: ClipRRect(
                                  borderRadius: const BorderRadius.vertical(top: Radius.circular(28)),
                                  child: QueuePanel(
                                    scrollController: scrollController,
                                    onJumped: () => _closeQueue(peekFraction),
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

class _TitleRow extends StatelessWidget {
  const _TitleRow({required this.track});

  final Track track;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.fromLTRB(Tk.margin + 4, 0, Tk.m, 0),
      child: Row(
        children: [
          Expanded(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text(track.title, maxLines: 1, overflow: TextOverflow.ellipsis, style: Tx.titleL.copyWith(fontSize: 25)),
                const SizedBox(height: 2),
                GestureDetector(
                  onTap: track.artist.isEmpty
                      ? null
                      : () {
                          Navigator.of(context).pop();
                          openArtist(context, track.artist, coverPath: track.path);
                        },
                  child: Text(track.displayArtist, maxLines: 1, overflow: TextOverflow.ellipsis, style: Tx.bodyL),
                ),
              ],
            ),
          ),
          IconButton(
            tooltip: track.liked ? 'Remove from Liked songs' : 'Add to Liked songs',
            iconSize: 28,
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
      padding: const EdgeInsets.symmetric(horizontal: Tk.l),
      child: Column(
        children: [
          SliderTheme(
            data: SliderTheme.of(context).copyWith(
              trackHeight: 3.5,
              activeTrackColor: Tk.accent,
              inactiveTrackColor: Tk.seekRail,
              thumbColor: Tk.accent,
              overlayColor: const Color(0x22EBECF4),
              thumbShape: const RoundSliderThumbShape(enabledThumbRadius: 7.5),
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
          Padding(
            padding: const EdgeInsets.symmetric(horizontal: Tk.l),
            child: Row(
              mainAxisAlignment: MainAxisAlignment.spaceBetween,
              children: [
                Text(formatClock(shownMs), style: Tx.meta.copyWith(fontFeatures: Tx.tabular)),
                Text(formatClock(duration), style: Tx.meta.copyWith(fontFeatures: Tx.tabular)),
              ],
            ),
          ),
        ],
      ),
    );
  }
}

/// A toggle (shuffle, repeat): lit and marked with a dot when on, so its state is clear at a glance.
class _ToggleButton extends StatelessWidget {
  const _ToggleButton({required this.icon, required this.active, required this.tooltip, required this.onPressed});

  final IconData icon;
  final bool active;
  final String tooltip;
  final VoidCallback onPressed;

  @override
  Widget build(BuildContext context) {
    return SizedBox(
      width: 52,
      height: 56,
      child: Stack(
        alignment: Alignment.center,
        children: [
          IconButton(
            tooltip: tooltip,
            iconSize: 26,
            icon: Icon(icon, color: active ? Tk.accent : Tk.textTertiary),
            onPressed: onPressed,
          ),
          Positioned(
            bottom: 4,
            child: Container(
              width: 5,
              height: 5,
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
            iconSize: 40,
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
                width: 72,
                height: 72,
                child: Icon(s.isPlaying ? Icons.pause_rounded : Icons.play_arrow_rounded, size: 40, color: Tk.onAccent),
              ),
            ),
          ),
          IconButton(
            tooltip: 'Next',
            iconSize: 40,
            icon: const Icon(Icons.skip_next_rounded),
            onPressed: s.hasNext ? player.next : null,
          ),
          _ToggleButton(
            icon: s.repeat == 2 ? Icons.repeat_one_rounded : Icons.repeat_rounded,
            active: s.repeat != 0,
            tooltip: s.repeat == 0 ? 'Repeat off' : (s.repeat == 1 ? 'Repeat all' : 'Repeat one'),
            onPressed: player.cycleRepeat,
          ),
        ],
      ),
    );
  }
}

/// Lyrics, Sound, Sleep timer and Queue, one tap away from the player.
class _ToolsRow extends StatefulWidget {
  const _ToolsRow({required this.onOpenQueue});

  final VoidCallback onOpenQueue;

  @override
  State<_ToolsRow> createState() => _ToolsRowState();
}

class _ToolsRowState extends State<_ToolsRow> {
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
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: Tk.l),
      child: Row(
        mainAxisAlignment: MainAxisAlignment.spaceAround,
        children: [
          _Tool(
            icon: Icons.lyrics_outlined,
            label: 'Lyrics',
            onTap: () => Navigator.of(context).push<void>(MaterialPageRoute<void>(builder: (_) => const LyricsScreen())),
          ),
          _Tool(icon: Icons.tune_rounded, label: 'Sound', onTap: () => showSoundSheet(context)),
          _Tool(
            icon: _sleep.active ? Icons.bedtime_rounded : Icons.bedtime_outlined,
            label: _sleep.active ? _sleep.label : 'Sleep',
            active: _sleep.active,
            onTap: () async {
              await showSleepSheet(context);
              _refresh();
            },
          ),
          _Tool(icon: Icons.queue_music_rounded, label: 'Queue', onTap: widget.onOpenQueue),
        ],
      ),
    );
  }
}

class _Tool extends StatelessWidget {
  const _Tool({required this.icon, required this.label, required this.onTap, this.active = false});

  final IconData icon;
  final String label;
  final VoidCallback onTap;
  final bool active;

  @override
  Widget build(BuildContext context) {
    return InkResponse(
      onTap: onTap,
      radius: 40,
      child: SizedBox(
        width: 76,
        height: 58,
        child: Column(
          mainAxisAlignment: MainAxisAlignment.center,
          children: [
            Icon(icon, size: 26, color: active ? Tk.accent : Tk.textSecondary),
            const SizedBox(height: 3),
            Text(
              label,
              maxLines: 1,
              overflow: TextOverflow.ellipsis,
              style: Tx.label.copyWith(fontSize: 11.5, color: active ? Tk.accent : Tk.textTertiary),
            ),
          ],
        ),
      ),
    );
  }
}
