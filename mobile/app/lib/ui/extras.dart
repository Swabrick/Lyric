import 'dart:async';
import 'dart:io';
import 'dart:ui' as ui;

import 'package:flutter/material.dart';
import 'package:flutter/semantics.dart';

import '../app/services.dart';
import '../core/art_palette.dart';
import 'theme.dart';
import 'widgets.dart';

// ---------------------------------------------------------------- Coming soon

/// The small label put on anything whose feature is not built yet.
class ComingSoonPill extends StatelessWidget {
  const ComingSoonPill({super.key, this.compact = false});

  final bool compact;

  @override
  Widget build(BuildContext context) {
    return Container(
      padding: EdgeInsets.symmetric(horizontal: compact ? 8 : 10, vertical: compact ? 2 : 4),
      decoration: BoxDecoration(
        color: Tk.blueMid.withValues(alpha: 0.55),
        borderRadius: BorderRadius.circular(20),
        border: Border.all(color: Tk.info.withValues(alpha: 0.35)),
      ),
      child: Text(
        'Coming soon',
        style: Tx.label.copyWith(fontSize: compact ? 10.5 : 11.5, color: Tk.info, fontWeight: FontWeight.w600),
      ),
    );
  }
}

/// A short, honest message for a tap on a feature that is not built yet.
void showComingSoon(BuildContext context, String feature) => showToast(context, '$feature is coming soon');

/// A whole screen or tab body for a feature that is not built yet.
class ComingSoonPanel extends StatelessWidget {
  const ComingSoonPanel({super.key, required this.icon, required this.title, required this.message});

  final IconData icon;
  final String title;
  final String message;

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
              decoration: const BoxDecoration(
                shape: BoxShape.circle,
                gradient: LinearGradient(
                  begin: Alignment.topLeft,
                  end: Alignment.bottomRight,
                  colors: [Tk.blueMid, Tk.blueDeep],
                ),
              ),
              child: Icon(icon, size: 32, color: Tk.textPrimary),
            ),
            const SizedBox(height: Tk.xl),
            Text(title, style: Tx.titleM, textAlign: TextAlign.center),
            const SizedBox(height: Tk.s),
            Text(message, style: Tx.bodyL.copyWith(fontSize: 15), textAlign: TextAlign.center),
            const SizedBox(height: Tk.l),
            const ComingSoonPill(),
          ],
        ),
      ),
    );
  }
}

/// A row for a setting or action that is not built yet: dimmed, labelled, and it says so when tapped.
class ComingSoonTile extends StatelessWidget {
  const ComingSoonTile({super.key, required this.icon, required this.title, this.subtitle});

  final IconData icon;
  final String title;
  final String? subtitle;

  @override
  Widget build(BuildContext context) {
    return ListTile(
      leading: Icon(icon, color: Tk.textTertiary),
      title: Text(title, style: Tx.body.copyWith(color: Tk.textSecondary)),
      subtitle: subtitle == null ? null : Text(subtitle!, style: Tx.meta),
      trailing: const ComingSoonPill(compact: true),
      onTap: () => showComingSoon(context, title),
    );
  }
}

// ---------------------------------------------------------------- skeletons

/// A quiet pulsing block shown where content will appear (S-41). Respects Reduce Motion (no pulse).
class SkeletonBox extends StatefulWidget {
  const SkeletonBox({super.key, this.width, this.height = 16, this.radius = 8, this.circle = false});

  final double? width;
  final double height;
  final double radius;
  final bool circle;

  @override
  State<SkeletonBox> createState() => _SkeletonBoxState();
}

class _SkeletonBoxState extends State<SkeletonBox> with SingleTickerProviderStateMixin {
  late final AnimationController _controller =
      AnimationController(vsync: this, duration: const Duration(milliseconds: 1200));

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    if (MediaQuery.disableAnimationsOf(context)) {
      _controller.stop();
    } else if (!_controller.isAnimating) {
      _controller.repeat(reverse: true);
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
        final color = Color.lerp(Tk.surface2, Tk.surface3, Curves.easeInOut.transform(_controller.value))!;
        return Container(
          width: widget.width,
          height: widget.circle ? widget.width : widget.height,
          decoration: BoxDecoration(
            color: color,
            shape: widget.circle ? BoxShape.circle : BoxShape.rectangle,
            borderRadius: widget.circle ? null : BorderRadius.circular(widget.radius),
          ),
        );
      },
    );
  }
}

// ---------------------------------------------------------------- text that scrolls when it does not fit

/// One line of text. When it fits it just sits there; when it is too long it waits, slides to show the end, waits and
/// starts again, so the whole title can be read. It stays inside its box (the fade on the right edge marks that it
/// continues), so it can never run into the button beside it. Reduce Motion turns the movement off (an ellipsis).
class MarqueeText extends StatefulWidget {
  const MarqueeText(this.text, {super.key, required this.style});

  final String text;
  final TextStyle style;

  @override
  State<MarqueeText> createState() => _MarqueeTextState();
}

class _MarqueeTextState extends State<MarqueeText> with SingleTickerProviderStateMixin {
  static const double _pixelsPerSecond = 38;
  static const int _holdMs = 1800;

  late final AnimationController _controller = AnimationController(vsync: this);
  double _overflow = 0;

  @override
  void didUpdateWidget(MarqueeText oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.text != widget.text || oldWidget.style != widget.style) {
      _controller.stop();
      _overflow = 0;
    }
  }

  @override
  void dispose() {
    _controller.dispose();
    super.dispose();
  }

  void _sync(double overflow, bool allowMotion) {
    if (!allowMotion || overflow <= 1) {
      if (_controller.isAnimating) _controller.stop();
      _controller.value = 0;
      _overflow = 0;
      return;
    }
    if ((overflow - _overflow).abs() < 0.5 && _controller.isAnimating) return;
    _overflow = overflow;
    final travelMs = (overflow / _pixelsPerSecond * 1000).round();
    _controller
      ..duration = Duration(milliseconds: _holdMs * 2 + travelMs)
      ..repeat();
  }

  @override
  Widget build(BuildContext context) {
    final allowMotion = !MediaQuery.disableAnimationsOf(context);
    final scaler = MediaQuery.textScalerOf(context);
    return LayoutBuilder(
      builder: (context, constraints) {
        final painter = TextPainter(
          text: TextSpan(text: widget.text, style: widget.style),
          maxLines: 1,
          textDirection: TextDirection.ltr,
          textScaler: scaler,
        )..layout();
        final overflow = painter.width - constraints.maxWidth;
        final scrolls = overflow > 1 && allowMotion;
        WidgetsBinding.instance.addPostFrameCallback((_) {
          if (mounted) _sync(overflow, allowMotion);
        });
        if (!scrolls) {
          return Text(widget.text, maxLines: 1, overflow: TextOverflow.ellipsis, style: widget.style);
        }
        final travelMs = overflow / _pixelsPerSecond * 1000;
        final totalMs = _holdMs * 2 + travelMs;
        return Semantics(
          label: widget.text,
          excludeSemantics: true,
          child: ShaderMask(
            blendMode: BlendMode.dstIn,
            shaderCallback: (rect) => const LinearGradient(
              colors: [Colors.white, Colors.white, Colors.transparent],
              stops: [0, 0.94, 1],
            ).createShader(rect),
            child: ClipRect(
              child: AnimatedBuilder(
                animation: _controller,
                builder: (context, child) {
                  final t = _controller.value * totalMs;
                  final dx = t < _holdMs
                      ? 0.0
                      : (t < _holdMs + travelMs ? -overflow * (t - _holdMs) / travelMs : -overflow);
                  return OverflowBox(
                    alignment: Alignment.centerLeft,
                    minWidth: 0,
                    maxWidth: painter.width + 4,
                    child: Transform.translate(
                      offset: Offset(dx, 0),
                      child: Text(widget.text, maxLines: 1, softWrap: false, style: widget.style),
                    ),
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

// ---------------------------------------------------------------- swipe to change song

/// Wraps something so that a swipe left goes to the next song and a swipe right to the previous one (the mini
/// player, the cover and title of the full player). The content follows the finger, slides off when the swipe is long
/// or quick enough, and the new song slides in from the other side. With no next (or previous) song the content
/// resists and springs back. Screen-reader users get the same two actions as custom actions.
class SwipeSkip extends StatefulWidget {
  const SwipeSkip({
    super.key,
    required this.child,
    required this.onNext,
    required this.onPrevious,
    this.canNext = true,
    this.canPrevious = true,
  });

  final Widget child;
  final VoidCallback onNext;
  final VoidCallback onPrevious;
  final bool canNext;
  final bool canPrevious;

  @override
  State<SwipeSkip> createState() => _SwipeSkipState();
}

class _SwipeSkipState extends State<SwipeSkip> with SingleTickerProviderStateMixin {
  late final AnimationController _anim = AnimationController(vsync: this);
  double _dx = 0;
  double _from = 0;
  double _to = 0;
  Curve _curve = Curves.easeOutCubic;
  VoidCallback? _onDone;

  @override
  void initState() {
    super.initState();
    _anim.addListener(() {
      setState(() => _dx = _from + (_to - _from) * _curve.transform(_anim.value));
    });
    _anim.addStatusListener((status) {
      if (status == AnimationStatus.completed) {
        final done = _onDone;
        _onDone = null;
        done?.call();
      }
    });
  }

  @override
  void dispose() {
    _anim.dispose();
    super.dispose();
  }

  void _run(double to, int ms, Curve curve, {VoidCallback? then}) {
    _from = _dx;
    _to = to;
    _curve = curve;
    _onDone = then;
    _anim
      ..duration = Duration(milliseconds: ms)
      ..forward(from: 0);
  }

  void _update(DragUpdateDetails d) {
    _anim.stop();
    _onDone = null;
    final goingNext = _dx + d.delta.dx < 0;
    final allowed = goingNext ? widget.canNext : widget.canPrevious;
    final width = MediaQuery.sizeOf(context).width;
    setState(() => _dx = (_dx + d.delta.dx * (allowed ? 1 : 0.2)).clamp(-width, width));
  }

  void _end(DragEndDetails d) {
    final width = MediaQuery.sizeOf(context).width;
    final velocity = d.velocity.pixelsPerSecond.dx;
    final wantsNext = _dx < -72 || velocity < -900;
    final wantsPrevious = _dx > 72 || velocity > 900;
    final skip = (wantsNext && widget.canNext) ? 1 : ((wantsPrevious && widget.canPrevious) ? -1 : 0);
    if (skip == 0) {
      _run(0, 220, Curves.easeOutBack);
      return;
    }
    if (MediaQuery.disableAnimationsOf(context)) {
      setState(() => _dx = 0);
      skip > 0 ? widget.onNext() : widget.onPrevious();
      return;
    }
    // Slide out, switch the song, come in from the other side.
    _run(-skip * width * 0.55, 130, Curves.easeIn, then: () {
      skip > 0 ? widget.onNext() : widget.onPrevious();
      setState(() => _dx = skip * width * 0.3);
      _run(0, 240, Curves.easeOutCubic);
    });
  }

  @override
  Widget build(BuildContext context) {
    final width = MediaQuery.sizeOf(context).width;
    final fade = (1 - (_dx.abs() / (width * 0.8))).clamp(0.2, 1.0);
    return Semantics(
      customSemanticsActions: {
        if (widget.canNext) const CustomSemanticsAction(label: 'Next song'): widget.onNext,
        if (widget.canPrevious) const CustomSemanticsAction(label: 'Previous song'): widget.onPrevious,
      },
      child: GestureDetector(
        behavior: HitTestBehavior.translucent,
        onHorizontalDragUpdate: _update,
        onHorizontalDragEnd: _end,
        onHorizontalDragCancel: () => _run(0, 180, Curves.easeOut),
        child: Transform.translate(
          offset: Offset(_dx, 0),
          child: Opacity(opacity: fade, child: widget.child),
        ),
      ),
    );
  }
}

// ---------------------------------------------------------------- the player's backdrop

/// A gradient drawn from the cover's own colour: strong at the top, falling away to the app's black. The colour is
/// worked out once per cover (a 32 by 32 reduction of the picture) and remembered; while it is not known, and for
/// pictures with no colour, a calm blue-grey is used. Changes cross-fade.
class AmbientBackground extends StatefulWidget {
  const AmbientBackground({super.key, required this.artKey, required this.path, this.child});

  final String artKey;
  final String path;
  final Widget? child;

  @override
  State<AmbientBackground> createState() => _AmbientBackgroundState();
}

class _AmbientBackgroundState extends State<AmbientBackground> {
  static final Map<String, Ambient> _cache = <String, Ambient>{};

  Ambient _ambient = Ambient.neutral;
  String _loadedFor = '';

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    _resolve();
  }

  @override
  void didUpdateWidget(AmbientBackground oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.artKey != widget.artKey) _resolve();
  }

  Future<void> _resolve() async {
    final key = widget.artKey;
    if (key == _loadedFor) return;
    _loadedFor = key;
    final cached = _cache[key];
    if (cached != null) {
      setState(() => _ambient = cached);
      return;
    }
    if (widget.path.isEmpty) {
      setState(() => _ambient = Ambient.neutral);
      return;
    }
    Ambient result = Ambient.neutral;
    try {
      final file = await context.services.art.load(key, widget.path, 256);
      if (file != null) {
        final bytes = await File(file).readAsBytes();
        final codec = await ui.instantiateImageCodec(bytes, targetWidth: 32, targetHeight: 32);
        final frame = await codec.getNextFrame();
        final data = await frame.image.toByteData(format: ui.ImageByteFormat.rawRgba);
        frame.image.dispose();
        codec.dispose();
        if (data != null) {
          result = ambientFor(dominantColor(data.buffer.asUint8List(), 32, 32));
        }
      }
    } catch (_) {
      // No colour is not an error: the neutral blue-grey is used.
    }
    if (_cache.length > 80) _cache.remove(_cache.keys.first);
    _cache[key] = result;
    if (mounted && widget.artKey == key) setState(() => _ambient = result);
  }

  @override
  Widget build(BuildContext context) {
    return AnimatedContainer(
      duration: const Duration(milliseconds: 650),
      curve: Curves.easeOut,
      decoration: BoxDecoration(
        gradient: LinearGradient(
          begin: Alignment.topCenter,
          end: Alignment.bottomCenter,
          colors: [Color(_ambient.top.argb), Color(_ambient.bottom.argb), Tk.bg],
          stops: const [0, 0.62, 1],
        ),
      ),
      child: widget.child,
    );
  }
}
