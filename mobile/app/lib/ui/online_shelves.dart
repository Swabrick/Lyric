import 'package:flutter/material.dart';

import '../core/online_model.dart';
import 'extras.dart';
import 'theme.dart';

/// One shelf of the online feed. While there is no online source every shelf is a skeleton of the right shape (so the
/// page already looks like the finished one) and the whole shelf says "Coming soon" when tapped.
class OnlineShelfView extends StatelessWidget {
  const OnlineShelfView({super.key, required this.shelf});

  final OnlineShelf shelf;

  void _soon(BuildContext context) => showComingSoon(context, shelf.title);

  @override
  Widget build(BuildContext context) {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        Padding(
          padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.xxl, Tk.margin, Tk.m),
          child: Row(
            children: [
              Expanded(child: Text(shelf.title, style: Tx.titleM)),
              const ComingSoonPill(compact: true),
            ],
          ),
        ),
        switch (shelf.style) {
          ShelfStyle.covers => _covers(context),
          ShelfStyle.songRows => _songRows(context),
          ShelfStyle.artists => _artists(context),
          ShelfStyle.tiles => _tiles(context),
        },
      ],
    );
  }

  Widget _covers(BuildContext context) {
    return SizedBox(
      height: 206,
      child: ListView.separated(
        scrollDirection: Axis.horizontal,
        physics: const ClampingScrollPhysics(),
        padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
        itemCount: shelf.skeletonCount,
        separatorBuilder: (context, i) => const SizedBox(width: Tk.l),
        itemBuilder: (context, i) => GestureDetector(
          onTap: () => _soon(context),
          child: const SizedBox(
            width: 140,
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                SkeletonBox(width: 140, height: 140, radius: 14),
                SizedBox(height: Tk.s),
                SkeletonBox(width: 110, height: 12),
                SizedBox(height: 6),
                SkeletonBox(width: 70, height: 10),
              ],
            ),
          ),
        ),
      ),
    );
  }

  Widget _songRows(BuildContext context) {
    final columns = (shelf.skeletonCount / 3).ceil();
    final width = MediaQuery.sizeOf(context).width - Tk.margin - 36;
    return SizedBox(
      height: 3 * 62,
      child: ListView.builder(
        scrollDirection: Axis.horizontal,
        physics: const ClampingScrollPhysics(),
        padding: const EdgeInsets.only(left: Tk.margin),
        itemCount: columns,
        itemBuilder: (context, c) => SizedBox(
          width: width,
          child: Column(
            children: [
              for (var r = 0; r < 3; r++)
                GestureDetector(
                  behavior: HitTestBehavior.opaque,
                  onTap: () => _soon(context),
                  child: const SizedBox(
                    height: 62,
                    child: Row(
                      children: [
                        SkeletonBox(width: 48, height: 48, radius: 8),
                        SizedBox(width: Tk.m),
                        Expanded(
                          child: Column(
                            mainAxisAlignment: MainAxisAlignment.center,
                            crossAxisAlignment: CrossAxisAlignment.start,
                            children: [
                              SkeletonBox(width: 150, height: 12),
                              SizedBox(height: 7),
                              SkeletonBox(width: 90, height: 10),
                            ],
                          ),
                        ),
                        SizedBox(width: Tk.l),
                      ],
                    ),
                  ),
                ),
            ],
          ),
        ),
      ),
    );
  }

  Widget _artists(BuildContext context) {
    return SizedBox(
      height: 138,
      child: ListView.separated(
        scrollDirection: Axis.horizontal,
        physics: const ClampingScrollPhysics(),
        padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
        itemCount: shelf.skeletonCount,
        separatorBuilder: (context, i) => const SizedBox(width: Tk.l),
        itemBuilder: (context, i) => GestureDetector(
          onTap: () => _soon(context),
          child: const SizedBox(
            width: 96,
            child: Column(
              children: [
                SkeletonBox(width: 96, circle: true),
                SizedBox(height: Tk.s),
                SkeletonBox(width: 70, height: 12),
              ],
            ),
          ),
        ),
      ),
    );
  }

  Widget _tiles(BuildContext context) {
    final names = onlineGenreNames;
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
      child: Wrap(
        spacing: Tk.m,
        runSpacing: Tk.m,
        children: [
          for (var i = 0; i < shelf.skeletonCount; i++)
            _GenreTile(
              name: names[i % names.length],
              hue: coolHue(i),
              onTap: () => showComingSoon(context, names[i % names.length]),
            ),
        ],
      ),
    );
  }
}

/// A coloured tile for a mood or genre, always blue or green.
class _GenreTile extends StatelessWidget {
  const _GenreTile({required this.name, required this.hue, required this.onTap});

  final String name;
  final double hue;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final width = (MediaQuery.sizeOf(context).width - 2 * Tk.margin - Tk.m) / 2;
    final top = HSLColor.fromAHSL(1, hue, 0.45, 0.30).toColor();
    final bottom = HSLColor.fromAHSL(1, hue, 0.40, 0.16).toColor();
    return Semantics(
      button: true,
      label: '$name, coming soon',
      child: InkWell(
        borderRadius: BorderRadius.circular(14),
        onTap: onTap,
        child: Container(
          width: width,
          height: 64,
          padding: const EdgeInsets.symmetric(horizontal: Tk.l),
          alignment: Alignment.centerLeft,
          decoration: BoxDecoration(
            borderRadius: BorderRadius.circular(14),
            gradient: LinearGradient(begin: Alignment.topLeft, end: Alignment.bottomRight, colors: [top, bottom]),
          ),
          child: Text(name, style: Tx.body.copyWith(fontWeight: FontWeight.w600)),
        ),
      ),
    );
  }
}

/// The banner at the top of the online pages: honest about the state of the online part.
class OnlineBanner extends StatelessWidget {
  const OnlineBanner({super.key, this.compact = false});

  final bool compact;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
      child: Container(
        padding: const EdgeInsets.all(Tk.l),
        decoration: BoxDecoration(
          borderRadius: BorderRadius.circular(20),
          border: Border.all(color: Tk.hairline),
          gradient: const LinearGradient(
            begin: Alignment.topLeft,
            end: Alignment.bottomRight,
            colors: [Tk.blueMid, Tk.greenDeep],
          ),
        ),
        child: Row(
          children: [
            const Icon(Icons.public_rounded, color: Tk.textPrimary, size: 28),
            const SizedBox(width: Tk.l),
            Expanded(
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Text('Online music is on its way', style: Tx.body.copyWith(fontWeight: FontWeight.w600)),
                  const SizedBox(height: 2),
                  Text(
                    compact
                        ? 'New releases, charts and moods will appear here.'
                        : 'Mixes, new releases and charts will appear here. Your own music is in Downloads.',
                    style: Tx.meta.copyWith(color: Tk.textPrimary.withValues(alpha: 0.75)),
                  ),
                ],
              ),
            ),
          ],
        ),
      ),
    );
  }
}
