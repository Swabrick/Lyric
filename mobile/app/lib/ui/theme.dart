import 'package:flutter/material.dart';

/// The design tokens of the UI/UX brief (section 5): near-black surfaces, one accent, Inter.
class Tk {
  Tk._();

  // Colour (dark theme)
  static const bg = Color(0xFF030303);
  static const surface1 = Color(0xFF0D0F12);
  static const surface2 = Color(0xFF14171B);
  static const surface3 = Color(0xFF1C2025);
  static const hairline = Color(0xFF252730);
  static const stroke = Color(0xFF3A3F48);
  static const textPrimary = Color(0xFFFFFFFF);
  static const textSecondary = Color(0xFFA3A7B4);
  static const textTertiary = Color(0xFF8D929E);
  static const accent = Color(0xFFEBECF4);
  static const onAccent = Color(0xFF050507);
  static const track = Color(0xFF2A2D36);
  static const seekRail = Color(0xFF5A5F6B);
  static const error = Color(0xFFFF6B6B);
  static const warning = Color(0xFF7FD6C2); // teal: the palette has no yellow, orange or brown
  static const success = Color(0xFF5FD39A);
  static const info = Color(0xFF7DB4FF);
  static const scrim = Color(0x9E000000);

  // The cool accents (shades of blue and green) that replace every brownish tone.
  static const blueDeep = Color(0xFF16263B);
  static const blueMid = Color(0xFF24466E);
  static const greenDeep = Color(0xFF123428);
  static const greenMid = Color(0xFF1F5B46);

  // The floating bottom dock: the bar is about 90 percent see-through, the line above it is invisible.
  static const dockFill = Color(0x1A030303);
  static const dockScrim = Color(0x59000000);

  // Spacing (4 pt base)
  static const double xs = 4;
  static const double s = 8;
  static const double m = 12;
  static const double l = 16;
  static const double xl = 20;
  static const double xxl = 24;
  static const double xxxl = 32;

  /// Screen side margin.
  static const double margin = 24;

  /// Room for the mini player (62) + gap (8) + tab bar, so content never hides behind them.
  static const double shellBottomInset = 170;
  static const double miniPlayerHeight = 62;
  static const double tabBarHeight = 64;
}

/// The type scale (section 5.2). Sizes are in logical pixels and scale with the system text size.
class Tx {
  Tx._();

  static const _family = 'Inter';

  static const display = TextStyle(
    fontFamily: _family,
    fontSize: 40,
    height: 46 / 40,
    fontWeight: FontWeight.w600,
    letterSpacing: -0.5,
    color: Tk.textPrimary,
  );
  static const titleL = TextStyle(
    fontFamily: _family,
    fontSize: 29,
    height: 34 / 29,
    fontWeight: FontWeight.w600,
    color: Tk.textPrimary,
  );
  static const titleM = TextStyle(
    fontFamily: _family,
    fontSize: 22,
    height: 28 / 22,
    fontWeight: FontWeight.w500,
    color: Tk.textPrimary,
  );
  static const bodyL = TextStyle(
    fontFamily: _family,
    fontSize: 17.5,
    height: 24 / 17.5,
    fontWeight: FontWeight.w400,
    color: Tk.textSecondary,
  );
  static const body = TextStyle(
    fontFamily: _family,
    fontSize: 15,
    height: 20 / 15,
    fontWeight: FontWeight.w500,
    color: Tk.textPrimary,
  );
  static const meta = TextStyle(
    fontFamily: _family,
    fontSize: 12.5,
    height: 17 / 12.5,
    fontWeight: FontWeight.w400,
    color: Tk.textSecondary,
  );
  static const label = TextStyle(
    fontFamily: _family,
    fontSize: 12,
    height: 16 / 12,
    fontWeight: FontWeight.w500,
    color: Tk.textTertiary,
  );
  static const overline = TextStyle(
    fontFamily: _family,
    fontSize: 10.5,
    height: 14 / 10.5,
    fontWeight: FontWeight.w400,
    letterSpacing: 2.5,
    color: Tk.textTertiary,
  );

  /// Digits of equal width, so a ticking time does not jiggle.
  static const tabular = [FontFeature.tabularFigures()];
}

ThemeData buildTheme() {
  const scheme = ColorScheme.dark(
    primary: Tk.accent,
    onPrimary: Tk.onAccent,
    secondary: Tk.accent,
    onSecondary: Tk.onAccent,
    surface: Tk.bg,
    onSurface: Tk.textPrimary,
    error: Tk.error,
    onError: Tk.onAccent,
  );
  return ThemeData(
    useMaterial3: true,
    brightness: Brightness.dark,
    colorScheme: scheme,
    scaffoldBackgroundColor: Tk.bg,
    canvasColor: Tk.bg,
    fontFamily: 'Inter',
    splashFactory: InkRipple.splashFactory,
    dividerColor: Tk.hairline,
    appBarTheme: const AppBarTheme(
      backgroundColor: Tk.bg,
      elevation: 0,
      scrolledUnderElevation: 0,
      surfaceTintColor: Colors.transparent,
    ),
    bottomSheetTheme: const BottomSheetThemeData(
      backgroundColor: Tk.surface2,
      surfaceTintColor: Colors.transparent,
      modalBarrierColor: Tk.scrim,
      shape: RoundedRectangleBorder(borderRadius: BorderRadius.vertical(top: Radius.circular(28))),
      showDragHandle: false,
    ),
    dialogTheme: const DialogThemeData(
      backgroundColor: Tk.surface2,
      surfaceTintColor: Colors.transparent,
    ),
    snackBarTheme: const SnackBarThemeData(
      backgroundColor: Tk.surface3,
      contentTextStyle: TextStyle(fontFamily: 'Inter', fontSize: 14, color: Tk.textPrimary),
      actionTextColor: Tk.accent,
      behavior: SnackBarBehavior.floating,
    ),
    inputDecorationTheme: const InputDecorationTheme(
      filled: true,
      fillColor: Tk.surface2,
      hintStyle: TextStyle(color: Tk.textTertiary),
    ),
    textSelectionTheme: const TextSelectionThemeData(cursorColor: Tk.accent),
  );
}
