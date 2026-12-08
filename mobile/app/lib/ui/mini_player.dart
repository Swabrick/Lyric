import 'package:flutter/material.dart';

import '../app/services.dart';
import '../core/models.dart';
import 'nav.dart';
import 'theme.dart';
import 'widgets.dart';

/// The bar above the tab bar: what is playing, play/pause, next. Tapping it opens the full player.
class MiniPlayer extends StatelessWidget {
  const MiniPlayer({super.key});

  @override
  Widget build(BuildContext context) {
    final player = context.services.player;
    return StreamBuilder<PlayerSnapshot>(
      stream: player.snapshots,
      initialData: player.latest,
      builder: (context, snap) {
        final s = snap.data ?? const PlayerSnapshot();
        final track = s.track;
        if (track == null) return const SizedBox.shrink();
        return Material(
          color: Tk.surface1,
          clipBehavior: Clip.antiAlias,
          shape: RoundedRectangleBorder(
            borderRadius: BorderRadius.circular(18),
            side: const BorderSide(color: Tk.hairline),
          ),
          child: InkWell(
            onTap: () => openNowPlaying(context),
            child: SizedBox(
              height: Tk.miniPlayerHeight,
              child: Stack(
                children: [
                  Padding(
                    padding: const EdgeInsets.fromLTRB(8, 0, 4, 2),
                    child: Row(
                      children: [
                        ArtImage(artKey: track.artKey, path: track.path, size: 46, radius: 10),
                        const SizedBox(width: Tk.m),
                        Expanded(
                          child: Column(
                            mainAxisAlignment: MainAxisAlignment.center,
                            crossAxisAlignment: CrossAxisAlignment.start,
                            children: [
                              Text(track.title, maxLines: 1, overflow: TextOverflow.ellipsis, style: Tx.body.copyWith(fontSize: 14.5)),
                              Text(track.displayArtist, maxLines: 1, overflow: TextOverflow.ellipsis, style: Tx.meta),
                            ],
                          ),
                        ),
                        IconButton(
                          tooltip: s.isPlaying ? 'Pause' : 'Play',
                          iconSize: 30,
                          icon: Icon(s.isPlaying ? Icons.pause_rounded : Icons.play_arrow_rounded),
                          onPressed: () {
                            final error = player.togglePlay();
                            if (error != null) showToast(context, error);
                          },
                        ),
                        IconButton(
                          tooltip: 'Next',
                          iconSize: 28,
                          icon: const Icon(Icons.skip_next_rounded),
                          onPressed: s.hasNext ? player.next : null,
                        ),
                      ],
                    ),
                  ),
                  Positioned(
                    left: 0,
                    right: 0,
                    bottom: 0,
                    height: 2,
                    child: ColoredBox(
                      color: Tk.track,
                      child: Align(
                        alignment: Alignment.centerLeft,
                        child: FractionallySizedBox(
                          widthFactor: s.progress,
                          child: const ColoredBox(color: Tk.accent, child: SizedBox(height: 2)),
                        ),
                      ),
                    ),
                  ),
                ],
              ),
            ),
          ),
        );
      },
    );
  }
}

/// A pushed screen with the mini player under it, so the music stays in reach everywhere.
class DetailScaffold extends StatelessWidget {
  const DetailScaffold({super.key, required this.child});

  final Widget child;

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      body: child,
      bottomNavigationBar: const SafeArea(
        top: false,
        child: Padding(padding: EdgeInsets.fromLTRB(Tk.m, 0, Tk.m, Tk.s), child: MiniPlayer()),
      ),
    );
  }
}
