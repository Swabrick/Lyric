import 'dart:async';

import 'package:flutter/material.dart';

import '../app/services.dart';
import '../core/models.dart';
import 'theme.dart';
import 'widgets.dart';

/// The queue, as the content of the drawer at the bottom of the player: a handle, "UP NEXT", and the songs that
/// will play. Tap a song to jump to it, tap the cross to take it out.
class QueuePanel extends StatefulWidget {
  const QueuePanel({super.key, required this.scrollController, required this.onJumped});

  /// The drawer's controller: the list must use it so that dragging the list also moves the drawer.
  final ScrollController scrollController;

  /// Called after a jump, so the drawer can close.
  final VoidCallback onJumped;

  @override
  State<QueuePanel> createState() => _QueuePanelState();
}

class _QueuePanelState extends State<QueuePanel> {
  List<Track> _upcoming = const [];
  StreamSubscription<(String?, bool)>? _subscription;
  String? _lastPath;
  bool _started = false;

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    if (!_started) {
      _started = true;
      final player = context.services.player;
      _lastPath = player.latest.track?.path;
      _load();
      // The list changes when a different song starts (and when shuffle or repeat reshuffles what waits).
      _subscription = player.nowPlaying.listen((now) {
        if (now.$1 != _lastPath) {
          _lastPath = now.$1;
          if (mounted) _load();
        }
      });
    }
  }

  @override
  void dispose() {
    _subscription?.cancel();
    super.dispose();
  }

  void _load() => setState(() => _upcoming = context.services.player.upcoming());

  @override
  Widget build(BuildContext context) {
    final player = context.services.player;
    final bottom = MediaQuery.paddingOf(context).bottom;
    final shown = _upcoming.length > 60 ? 60 : _upcoming.length;
    return CustomScrollView(
      controller: widget.scrollController,
      slivers: [
        SliverToBoxAdapter(
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              const SheetHandle(),
              Padding(
                padding: const EdgeInsets.fromLTRB(Tk.margin, 0, Tk.xs, 0),
                child: SizedBox(
                  height: 40,
                  child: Row(
                    children: [
                      const Expanded(child: Text('UP NEXT', style: Tx.overline)),
                      if (_upcoming.isNotEmpty) Text(songCount(_upcoming.length), style: Tx.label),
                      // Repeat lives here, with the queue it acts on, not beside the transport.
                      StreamBuilder<PlayerSnapshot>(
                        stream: player.snapshots,
                        initialData: player.latest,
                        builder: (context, snap) {
                          final repeat = snap.data?.repeat ?? 0;
                          return IconButton(
                            tooltip: repeat == 0 ? 'Repeat off' : (repeat == 1 ? 'Repeat all' : 'Repeat one'),
                            iconSize: 21,
                            icon: Icon(
                              repeat == 2 ? Icons.repeat_one_rounded : Icons.repeat_rounded,
                              color: repeat == 0 ? Tk.textTertiary : Tk.accent,
                            ),
                            onPressed: player.cycleRepeat,
                          );
                        },
                      ),
                    ],
                  ),
                ),
              ),
            ],
          ),
        ),
        if (_upcoming.isEmpty)
          const SliverToBoxAdapter(
            child: Padding(
              padding: EdgeInsets.fromLTRB(Tk.margin, Tk.l, Tk.margin, Tk.l),
              child: Text('Nothing is waiting after this song.', style: Tx.meta),
            ),
          )
        else
          SliverList.builder(
            itemCount: shown,
            itemBuilder: (context, i) {
              final track = _upcoming[i];
              return TrackTile(
                key: ValueKey('q$i-${track.path}'),
                track: track,
                onTap: () {
                  if (player.jumpToUpcoming(i)) {
                    widget.onJumped();
                  } else {
                    showToast(context, "Can't jump to that song yet");
                  }
                },
                trailing: IconButton(
                  tooltip: 'Remove from queue',
                  icon: const Icon(Icons.close_rounded, color: Tk.textTertiary),
                  onPressed: () {
                    if (player.removeUpcoming(i)) {
                      _load();
                    } else {
                      showToast(context, 'This song is already about to play');
                    }
                  },
                ),
              );
            },
          ),
        SliverToBoxAdapter(child: SizedBox(height: bottom + Tk.xxl)),
      ],
    );
  }
}
