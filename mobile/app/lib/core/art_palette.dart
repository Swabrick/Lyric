import 'dart:math' as math;
import 'dart:typed_data';

/// A colour as three 0..255 numbers. Plain data, no Flutter, so the picking rules are checked without a phone.
class Rgb {
  const Rgb(this.r, this.g, this.b);

  final int r;
  final int g;
  final int b;

  int get argb => 0xFF000000 | (r << 16) | (g << 8) | b;

  @override
  bool operator ==(Object other) => other is Rgb && other.r == r && other.g == g && other.b == b;

  @override
  int get hashCode => Object.hash(r, g, b);

  @override
  String toString() => 'Rgb($r, $g, $b)';
}

/// Hue 0..360, saturation 0..1, lightness 0..1.
class Hsl {
  const Hsl(this.h, this.s, this.l);

  final double h;
  final double s;
  final double l;
}

Hsl rgbToHsl(Rgb c) {
  final r = c.r / 255, g = c.g / 255, b = c.b / 255;
  final maxC = math.max(r, math.max(g, b));
  final minC = math.min(r, math.min(g, b));
  final l = (maxC + minC) / 2;
  final d = maxC - minC;
  if (d == 0) return Hsl(0, 0, l);
  final s = l > 0.5 ? d / (2 - maxC - minC) : d / (maxC + minC);
  double h;
  if (maxC == r) {
    h = ((g - b) / d) % 6;
  } else if (maxC == g) {
    h = (b - r) / d + 2;
  } else {
    h = (r - g) / d + 4;
  }
  h *= 60;
  if (h < 0) h += 360;
  return Hsl(h, s, l);
}

Rgb hslToRgb(Hsl c) {
  final h = c.h % 360, s = c.s.clamp(0.0, 1.0), l = c.l.clamp(0.0, 1.0);
  final k = (1 - (2 * l - 1).abs()) * s;
  final x = k * (1 - ((h / 60) % 2 - 1).abs());
  final m = l - k / 2;
  double r, g, b;
  if (h < 60) {
    r = k;
    g = x;
    b = 0;
  } else if (h < 120) {
    r = x;
    g = k;
    b = 0;
  } else if (h < 180) {
    r = 0;
    g = k;
    b = x;
  } else if (h < 240) {
    r = 0;
    g = x;
    b = k;
  } else if (h < 300) {
    r = x;
    g = 0;
    b = k;
  } else {
    r = k;
    g = 0;
    b = x;
  }
  int to255(double v) => ((v + m) * 255).round().clamp(0, 255);
  return Rgb(to255(r), to255(g), to255(b));
}

/// Brown is dark orange or dark yellow: hues roughly 10 to 60 degrees that are not bright. The design asks for no
/// brown anywhere in the interface, so a cover whose colour lands there is tinted blue instead.
bool isBrownish(Hsl c) => c.h >= 10 && c.h <= 62 && c.s > 0.12 && c.l < 0.62;

/// The colour that should tint the player page for a cover picture.
///
/// [rgba] is the picture reduced to a small size (about 32 by 32), 4 bytes per pixel. Pixels are put in 12 hue
/// groups; each group's weight is the number of pixels, boosted by saturation (a vivid blue beats a lot of grey)
/// and ignoring near-black and near-white pixels (letterbox bars, paper backgrounds). The winning group's average is
/// returned. Null when the picture has no usable colour (all grey, black or white): the caller then uses a neutral
/// blue-grey.
Rgb? dominantColor(Uint8List rgba, int width, int height) {
  if (width <= 0 || height <= 0 || rgba.length < width * height * 4) return null;
  final weight = List<double>.filled(12, 0);
  final sumR = List<double>.filled(12, 0);
  final sumG = List<double>.filled(12, 0);
  final sumB = List<double>.filled(12, 0);
  final count = List<int>.filled(12, 0);
  for (var i = 0; i < width * height; i++) {
    final a = rgba[i * 4 + 3];
    if (a < 200) continue;
    final c = Rgb(rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]);
    final hsl = rgbToHsl(c);
    if (hsl.l < 0.08 || hsl.l > 0.94 || hsl.s < 0.10) continue;
    final bucket = (hsl.h / 30).floor() % 12;
    final w = 0.35 + hsl.s * 1.4;
    weight[bucket] += w;
    sumR[bucket] += c.r * w;
    sumG[bucket] += c.g * w;
    sumB[bucket] += c.b * w;
    count[bucket]++;
  }
  var best = -1;
  var bestWeight = 0.0;
  for (var b = 0; b < 12; b++) {
    if (weight[b] > bestWeight) {
      bestWeight = weight[b];
      best = b;
    }
  }
  // Fewer than 4 percent of the pixels carrying colour: it is a grey picture.
  if (best < 0 || count.fold<int>(0, (a, b) => a + b) < width * height * 0.04) return null;
  return Rgb(
    (sumR[best] / weight[best]).round().clamp(0, 255),
    (sumG[best] / weight[best]).round().clamp(0, 255),
    (sumB[best] / weight[best]).round().clamp(0, 255),
  );
}

/// The two colours of the page: a calm tint for the top and a deep one for the bottom, both dark enough for white
/// text. Brownish covers are moved to blue; grey covers get a neutral blue-grey.
class Ambient {
  const Ambient(this.top, this.bottom);

  final Rgb top;
  final Rgb bottom;

  /// What the page uses before a colour is known (and for covers without colour).
  static const neutral = Ambient(Rgb(0x23, 0x2B, 0x3A), Rgb(0x0A, 0x0C, 0x10));
}

Ambient ambientFor(Rgb? dominant) {
  if (dominant == null) return Ambient.neutral;
  var hsl = rgbToHsl(dominant);
  if (isBrownish(hsl)) hsl = Hsl(208, math.max(0.30, hsl.s * 0.8), hsl.l);
  // Muted, not shouting: saturation capped, lightness held in a band that keeps white text readable.
  final top = hslToRgb(Hsl(hsl.h, hsl.s.clamp(0.22, 0.62), hsl.l.clamp(0.24, 0.36)));
  final bottom = hslToRgb(Hsl(hsl.h, hsl.s.clamp(0.18, 0.40), 0.06));
  return Ambient(top, bottom);
}
