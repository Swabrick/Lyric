import 'dart:async';
import 'dart:io';
import 'dart:math' as math;

import 'package:flutter/material.dart';

import '../app/services.dart';
import '../core/models.dart';
import '../core/online_model.dart';
import 'theme.dart';

/// Breathing room under the last row of a list (the mini player and tab bar are outside the list).
const double kShellInset = 150;

/// The same on a pushed screen.
const double kDetailInset = 24;

// ---------------------------------------------------------------- cover art

/// Cover art for an album (or a song), with a quiet placeholder while it loads or when there is none.
class ArtImage extends StatelessWidget {
  const ArtImage({
    super.key,
    required this.artKey,
    required this.path,
    this.size = 56,
    this.radius = 8,
    this.circle = false,
    this.px,
    this.icon = Icons.music_note_rounded,
  });

  /// One key per album (all its songs share one picture).
  final String artKey;

  /// A song file to cut the picture from (any song of the album).
  final String path;
  final double size;
  final double radius;
  final bool circle;

  /// The size of the cached picture. Normally left out: it is chosen from the size on screen and the screen's
  /// density (256, 512 or 1024 pixels), so nothing is ever stretched.
  final int? px;
  final IconData icon;

  @override
  Widget build(BuildContext context) {
    final cache = context.services.art;
    final physical = size * MediaQuery.devicePixelRatioOf(context);
    final request = px ?? (physical <= 256 ? 256 : (physical <= 512 ? 512 : 1024));
    final borderRadius = BorderRadius.circular(circle ? size / 2 : radius);
    return SizedBox(
      width: size,
      height: size,
      child: ClipRRect(
        borderRadius: borderRadius,
        child: path.isEmpty
            ? _placeholder()
            : FutureBuilder<String?>(
                future: cache.load(artKey, path, request),
                builder: (context, snap) {
                  final file = snap.data;
                  if (file == null) return _placeholder();
                  return Image.file(
                    File(file),
                    width: size,
                    height: size,
                    fit: BoxFit.cover,
                    gaplessPlayback: true,
                    filterQuality: FilterQuality.high,
                    cacheWidth: physical.round().clamp(64, 2048),
                    errorBuilder: (context, error, stack) => _placeholder(),
                  );
                },
              ),
      ),
    );
  }

  Widget _placeholder() {
    // Blues and greens only: no brown or warm tone ever shows through a missing cover.
    final hue = artKey == 'liked'
        ? 152.0
        : artKey == 'new-playlist'
            ? 210.0
            : coolHue(artKey.hashCode & 0x7fffffff);
    final strong = artKey == 'liked' || artKey == 'new-playlist';
    final top = HSLColor.fromAHSL(1, hue, strong ? 0.42 : 0.30, strong ? 0.30 : 0.22).toColor();
    final bottom = HSLColor.fromAHSL(1, hue, strong ? 0.38 : 0.26, strong ? 0.16 : 0.10).toColor();
    return DecoratedBox(
      decoration: BoxDecoration(
        gradient: LinearGradient(begin: Alignment.topLeft, end: Alignment.bottomRight, colors: [top, bottom]),
      ),
      child: Center(child: Icon(icon, size: size * 0.38, color: Tk.textTertiary)),
    );
  }
}

// ---------------------------------------------------------------- equaliser bars (the playing row)

class EqBars extends StatefulWidget {
  const EqBars({super.key, this.animate = true, this.color = Tk.textPrimary});

  final bool animate;
  final Color color;

  @override
  State<EqBars> createState() => _EqBarsState();
}

class _EqBarsState extends State<EqBars> with SingleTickerProviderStateMixin {
  late final AnimationController _controller =
      AnimationController(vsync: this, duration: const Duration(milliseconds: 900));

  @override
  void initState() {
    super.initState();
    if (widget.animate) _controller.repeat();
  }

  @override
  void didUpdateWidget(EqBars oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (widget.animate && !_controller.isAnimating) {
      _controller.repeat();
    } else if (!widget.animate && _controller.isAnimating) {
      _controller.stop();
    }
  }

  @override
  void dispose() {
    _controller.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    return AnimatedBuilder(
      animation: _controller,
      builder: (context, child) {
        double height(double phase) => widget.animate ? 5 + 11 * (0.5 + 0.5 * math.sin(2 * math.pi * (_controller.value + phase))) : 9;
        Widget bar(double h) => Container(
              width: 3,
              height: h,
              decoration: BoxDecoration(color: widget.color, borderRadius: BorderRadius.circular(1.5)),
            );
        return SizedBox(
          width: 18,
          height: 16,
          child: Row(
            mainAxisAlignment: MainAxisAlignment.spaceBetween,
            crossAxisAlignment: CrossAxisAlignment.end,
            children: [bar(height(0)), bar(height(0.33)), bar(height(0.66))],
          ),
        );
      },
    );
  }
}

// ---------------------------------------------------------------- song row

/// One song in a list: cover, title, artist, and a menu button. The playing song is marked on its cover.
class TrackTile extends StatelessWidget {
  const TrackTile({
    super.key,
    required this.track,
    required this.onTap,
    this.onMenu,
    this.index,
    this.subtitle,
    this.trailing,
    this.showArt = true,
  });

  final Track track;
  final VoidCallback onTap;
  final VoidCallback? onMenu;

  /// A number shown instead of the cover (the track number inside an album).
  final int? index;
  final String? subtitle;
  final Widget? trailing;
  final bool showArt;

  @override
  Widget build(BuildContext context) {
    final player = context.services.player;
    return StreamBuilder<(String?, bool)>(
      stream: player.nowPlaying,
      initialData: player.nowPlayingNow,
      builder: (context, snap) {
        final now = snap.data;
        final isCurrent = now != null && now.$1 == track.path;
        final isPlaying = isCurrent && now.$2;
        final missing = !track.available;
        return InkWell(
          onTap: missing ? () => showToast(context, 'This song is not on this phone right now') : onTap,
          onLongPress: onMenu,
          child: Opacity(
            opacity: missing ? 0.45 : 1,
            child: ConstrainedBox(
            constraints: const BoxConstraints(minHeight: 60),
            child: Padding(
              padding: const EdgeInsets.fromLTRB(Tk.margin, 6, Tk.xs, 6),
              child: Row(
                children: [
                  if (index != null)
                    SizedBox(
                      width: 32,
                      child: isCurrent
                          ? Align(alignment: Alignment.centerLeft, child: EqBars(animate: isPlaying))
                          : Text('$index', style: Tx.meta.copyWith(fontFeatures: Tx.tabular)),
                    )
                  else if (showArt)
                    Stack(
                      alignment: Alignment.center,
                      children: [
                        ArtImage(artKey: track.artKey, path: track.path, size: 46, radius: 8),
                        if (isCurrent)
                          Container(
                            width: 46,
                            height: 46,
                            decoration: BoxDecoration(color: const Color(0x99000000), borderRadius: BorderRadius.circular(8)),
                            child: Center(child: EqBars(animate: isPlaying)),
                          ),
                      ],
                    ),
                  SizedBox(width: index != null || showArt ? Tk.m : 0),
                  Expanded(
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.start,
                      mainAxisSize: MainAxisSize.min,
                      children: [
                        Text(
                          track.title,
                          maxLines: 1,
                          overflow: TextOverflow.ellipsis,
                          style: Tx.body.copyWith(fontWeight: isCurrent ? FontWeight.w600 : FontWeight.w500),
                        ),
                        const SizedBox(height: 2),
                        Text(
                          missing ? 'Not on this device' : (subtitle ?? track.displayArtist),
                          maxLines: 1,
                          overflow: TextOverflow.ellipsis,
                          style: Tx.meta,
                        ),
                      ],
                    ),
                  ),
                  if (trailing != null) trailing!,
                  if (onMenu != null)
                    IconButton(
                      tooltip: 'More',
                      icon: const Icon(Icons.more_vert_rounded, color: Tk.textTertiary),
                      onPressed: onMenu,
                    ),
                ],
              ),
            ),
            ),
          ),
        );
      },
    );
  }
}

// ---------------------------------------------------------------- small building blocks

class SectionHeader extends StatelessWidget {
  const SectionHeader(this.title, {super.key, this.actionLabel, this.onAction});

  final String title;
  final String? actionLabel;
  final VoidCallback? onAction;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.fromLTRB(Tk.margin, Tk.xxl, Tk.margin, Tk.m),
      child: Row(
        children: [
          Expanded(child: Text(title, style: Tx.titleM)),
          if (actionLabel != null)
            TextButton(
              onPressed: onAction,
              child: Text(actionLabel!, style: Tx.meta.copyWith(color: Tk.accent)),
            ),
        ],
      ),
    );
  }
}

class PillButton extends StatelessWidget {
  const PillButton({super.key, required this.label, this.icon, this.onTap, this.filled = true});

  final String label;
  final IconData? icon;
  final VoidCallback? onTap;
  final bool filled;

  @override
  Widget build(BuildContext context) {
    final foreground = filled ? Tk.onAccent : Tk.textPrimary;
    return Material(
      color: filled ? Tk.accent : Colors.transparent,
      shape: StadiumBorder(side: filled ? BorderSide.none : const BorderSide(color: Tk.stroke)),
      child: InkWell(
        customBorder: const StadiumBorder(),
        onTap: onTap,
        child: SizedBox(
          height: 46,
          child: Padding(
            padding: const EdgeInsets.symmetric(horizontal: Tk.xl),
            child: Row(
              mainAxisSize: MainAxisSize.min,
              mainAxisAlignment: MainAxisAlignment.center,
              children: [
                if (icon != null) ...[Icon(icon, size: 20, color: foreground), const SizedBox(width: Tk.s)],
                Text(label, style: Tx.body.copyWith(color: foreground, fontWeight: FontWeight.w600)),
              ],
            ),
          ),
        ),
      ),
    );
  }
}

/// A short "nothing here yet" panel with an optional action.
class EmptyState extends StatelessWidget {
  const EmptyState({
    super.key,
    required this.icon,
    required this.title,
    required this.message,
    this.actionLabel,
    this.onAction,
  });

  final IconData icon;
  final String title;
  final String message;
  final String? actionLabel;
  final VoidCallback? onAction;

  @override
  Widget build(BuildContext context) {
    return Center(
      child: Padding(
        padding: const EdgeInsets.all(Tk.xxxl),
        child: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            Container(
              width: 72,
              height: 72,
              decoration: const BoxDecoration(color: Tk.surface2, shape: BoxShape.circle),
              child: Icon(icon, size: 32, color: Tk.textSecondary),
            ),
            const SizedBox(height: Tk.xl),
            Text(title, style: Tx.titleM, textAlign: TextAlign.center),
            const SizedBox(height: Tk.s),
            Text(message, style: Tx.bodyL.copyWith(fontSize: 15), textAlign: TextAlign.center),
            if (actionLabel != null) ...[
              const SizedBox(height: Tk.xxl),
              PillButton(label: actionLabel!, onTap: onAction),
            ],
          ],
        ),
      ),
    );
  }
}

/// A toast above the bars at the bottom, with an optional action ("Undo").
void showToast(BuildContext context, String message, {String? actionLabel, VoidCallback? onAction}) {
  final messenger = ScaffoldMessenger.maybeOf(context);
  if (messenger == null) return;
  messenger
    ..hideCurrentSnackBar()
    ..showSnackBar(
      SnackBar(
        content: Text(message),
        duration: const Duration(seconds: 4),
        // A toast with an action stays until tapped unless it is told not to (Flutter's default).
        persist: false,
        margin: const EdgeInsets.fromLTRB(Tk.l, 0, Tk.l, Tk.m),
        shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(14)),
        action: actionLabel == null ? null : SnackBarAction(label: actionLabel, onPressed: onAction ?? () {}),
      ),
    );
}

/// The grab handle at the top of a bottom sheet.
class SheetHandle extends StatelessWidget {
  const SheetHandle({super.key});

  @override
  Widget build(BuildContext context) {
    return Center(
      child: Container(
        width: 44,
        height: 5,
        margin: const EdgeInsets.only(top: Tk.m, bottom: Tk.m),
        decoration: BoxDecoration(color: Tk.stroke, borderRadius: BorderRadius.circular(3)),
      ),
    );
  }
}

/// A list row inside a sheet: icon, label, optional detail.
class SheetAction extends StatelessWidget {
  const SheetAction({super.key, required this.icon, required this.label, required this.onTap, this.color});

  final IconData icon;
  final String label;
  final VoidCallback onTap;
  final Color? color;

  @override
  Widget build(BuildContext context) {
    return InkWell(
      onTap: onTap,
      child: SizedBox(
        height: 54,
        child: Padding(
          padding: const EdgeInsets.symmetric(horizontal: Tk.margin),
          child: Row(
            children: [
              Icon(icon, color: color ?? Tk.textSecondary, size: 24),
              const SizedBox(width: Tk.l),
              Expanded(child: Text(label, style: Tx.body.copyWith(color: color ?? Tk.textPrimary))),
            ],
          ),
        ),
      ),
    );
  }
}

/// A rounded label that can be switched on (filter chips, library segments).
class Segment extends StatelessWidget {
  const Segment({super.key, required this.label, required this.selected, required this.onTap});

  final String label;
  final bool selected;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    return Material(
      color: selected ? Tk.accent : Tk.surface2,
      shape: const StadiumBorder(),
      child: InkWell(
        customBorder: const StadiumBorder(),
        onTap: onTap,
        child: Padding(
          padding: const EdgeInsets.symmetric(horizontal: Tk.l, vertical: 9),
          child: Text(
            label,
            style: Tx.meta.copyWith(
              fontSize: 13.5,
              fontWeight: FontWeight.w500,
              color: selected ? Tk.onAccent : Tk.textSecondary,
            ),
          ),
        ),
      ),
    );
  }
}

/// A square cover with a title and a line under it, for horizontal shelves and the album grid.
class CoverCard extends StatelessWidget {
  const CoverCard({
    super.key,
    required this.artKey,
    required this.path,
    required this.title,
    required this.subtitle,
    required this.onTap,
    this.size = 140,
    this.circle = false,
  });

  final String artKey;
  final String path;
  final String title;
  final String subtitle;
  final VoidCallback onTap;
  final double size;
  final bool circle;

  @override
  Widget build(BuildContext context) {
    return SizedBox(
      width: size,
      child: InkWell(
        borderRadius: BorderRadius.circular(12),
        onTap: onTap,
        child: Column(
          crossAxisAlignment: circle ? CrossAxisAlignment.center : CrossAxisAlignment.start,
          children: [
            ArtImage(artKey: artKey, path: path, size: size, radius: 14, circle: circle),
            const SizedBox(height: Tk.s),
            Text(title, maxLines: 1, overflow: TextOverflow.ellipsis, style: Tx.body.copyWith(fontSize: 14)),
            const SizedBox(height: 1),
            Text(subtitle, maxLines: 1, overflow: TextOverflow.ellipsis, style: Tx.meta),
          ],
        ),
      ),
    );
  }
}

// ---------------------------------------------------------------- reload when the library changes

/// For a State that shows library data: [reload] runs once at the start and again after every change (a like, a
/// playlist edit, a finished scan).
mixin LibraryReloading<T extends StatefulWidget> on State<T> {
  StreamSubscription<void>? _librarySubscription;
  bool _libraryStarted = false;

  void reload();

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    if (!_libraryStarted) {
      _libraryStarted = true;
      reload();
      _librarySubscription = context.services.library.changes.listen((_) {
        if (mounted) reload();
      });
    }
  }

  @override
  void dispose() {
    _librarySubscription?.cancel();
    super.dispose();
  }
}

/// A row for an album, artist or playlist: picture, name, a line under it.
class EntityRow extends StatelessWidget {
  const EntityRow({
    super.key,
    required this.artKey,
    required this.path,
    required this.title,
    required this.subtitle,
    required this.onTap,
    this.circle = false,
    this.icon = Icons.music_note_rounded,
    this.trailing,
  });

  final String artKey;
  final String path;
  final String title;
  final String subtitle;
  final VoidCallback onTap;
  final bool circle;
  final IconData icon;
  final Widget? trailing;

  @override
  Widget build(BuildContext context) {
    return InkWell(
      onTap: onTap,
      child: ConstrainedBox(
        constraints: const BoxConstraints(minHeight: 62),
        child: Padding(
          padding: const EdgeInsets.symmetric(horizontal: Tk.margin, vertical: 6),
          child: Row(
            children: [
              ArtImage(artKey: artKey, path: path, size: 48, radius: 10, circle: circle, icon: icon),
              const SizedBox(width: Tk.m),
              Expanded(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  mainAxisSize: MainAxisSize.min,
                  children: [
                    Text(title, maxLines: 1, overflow: TextOverflow.ellipsis, style: Tx.body),
                    const SizedBox(height: 2),
                    Text(subtitle, maxLines: 1, overflow: TextOverflow.ellipsis, style: Tx.meta),
                  ],
                ),
              ),
              if (trailing != null) trailing! else const Icon(Icons.chevron_right_rounded, color: Tk.textTertiary),
            ],
          ),
        ),
      ),
    );
  }
}
