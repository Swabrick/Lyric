import 'dart:async';
import 'dart:convert';
import 'dart:io';

import 'engine_api.dart';

class EqPreset {
  const EqPreset(this.name, this.gains);
  final String name;
  final List<double> gains;
}

/// The same presets as the desktop app. Bands: 31 Hz, 62, 125, 250, 500, 1 k, 2 k, 4 k, 8 k, 16 k.
const List<EqPreset> eqPresets = [
  EqPreset('Flat', [0, 0, 0, 0, 0, 0, 0, 0, 0, 0]),
  EqPreset('Bass Boost', [6, 5, 4, 2, 0, 0, 0, 0, 0, 0]),
  EqPreset('Treble Boost', [0, 0, 0, 0, 0, 0, 2, 4, 5, 6]),
  EqPreset('Vocal', [-2, -2, -1, 1, 3, 4, 3, 1, 0, -1]),
  EqPreset('Rock', [5, 4, 2, -1, -2, -1, 2, 4, 5, 5]),
  EqPreset('Electronic', [5, 4, 1, 0, -2, 2, 1, 3, 4, 5]),
  EqPreset('Acoustic', [4, 4, 3, 1, 1, 1, 2, 3, 3, 2]),
];

const List<String> eqBandLabels = ['31', '62', '125', '250', '500', '1k', '2k', '4k', '8k', '16k'];

const double eqMaxGainDb = 12;

const List<String> loudnessModes = ['off', 'balanced', 'strong', 'night'];

String loudnessLabel(String mode) => switch (mode) {
      'off' => 'Off',
      'balanced' => 'Balanced',
      'strong' => 'Strong',
      'night' => 'Night',
      _ => mode,
    };

String loudnessHint(String mode) => switch (mode) {
      'off' => 'Songs play at the level they were mastered.',
      'balanced' => 'Songs are brought to a similar level, so you rarely reach for the volume.',
      'strong' => 'A tighter level between songs, for noisy places.',
      'night' => 'Quieter and calmer, so nothing wakes the house.',
      _ => '',
    };

const List<String> crossfeedLabels = ['Off', 'Weak', 'Normal', 'Strong'];

/// Everything the Sound sheet controls.
class SoundSettings {
  const SoundSettings({
    this.eq = const [0, 0, 0, 0, 0, 0, 0, 0, 0, 0],
    this.loudness = 'balanced',
    this.crossfeed = 0,
    this.crossfadeSeconds = 0,
    this.mono = false,
  });

  factory SoundSettings.fromJson(Object? decoded) {
    if (decoded is! Map) return const SoundSettings();
    final m = decoded.cast<String, Object?>();
    final rawEq = m['eq'];
    final List<double> eq = rawEq is List && rawEq.length == 10 && rawEq.every((e) => e is num)
        ? rawEq.map<double>((e) => (e as num).toDouble().clamp(-eqMaxGainDb, eqMaxGainDb).toDouble()).toList()
        : const <double>[0, 0, 0, 0, 0, 0, 0, 0, 0, 0];
    final loudness = m['loudness'];
    return SoundSettings(
      eq: List<double>.unmodifiable(eq),
      loudness: loudness is String && loudnessModes.contains(loudness) ? loudness : 'balanced',
      crossfeed: ((m['crossfeed'] as num?)?.toInt() ?? 0).clamp(0, 3).toInt(),
      crossfadeSeconds: ((m['crossfadeSeconds'] as num?)?.toDouble() ?? 0).clamp(0.0, 12.0).toDouble(),
      mono: m['mono'] == true,
    );
  }

  final List<double> eq;
  final String loudness;

  /// 0 off, 1 weak, 2 normal, 3 strong.
  final int crossfeed;
  final double crossfadeSeconds;
  final bool mono;

  SoundSettings copyWith({
    List<double>? eq,
    String? loudness,
    int? crossfeed,
    double? crossfadeSeconds,
    bool? mono,
  }) =>
      SoundSettings(
        eq: eq ?? this.eq,
        loudness: loudness ?? this.loudness,
        crossfeed: crossfeed ?? this.crossfeed,
        crossfadeSeconds: crossfadeSeconds ?? this.crossfadeSeconds,
        mono: mono ?? this.mono,
      );

  /// The preset these gains match, or "Custom".
  String get presetName {
    for (final p in eqPresets) {
      var same = true;
      for (var i = 0; i < 10; i++) {
        if ((p.gains[i] - eq[i]).abs() > 0.05) same = false;
      }
      if (same) return p.name;
    }
    return 'Custom';
  }

  bool get eqIsFlat => eq.every((g) => g.abs() < 0.05);

  Map<String, Object?> toJson() => {
        'eq': eq,
        'loudness': loudness,
        'crossfeed': crossfeed,
        'crossfadeSeconds': crossfadeSeconds,
        'mono': mono,
      };

  /// The request the engine takes, with everything in it.
  Map<String, Object?> toRequest() => {'op': 'apply', ...toJson(), 'gapless': true};
}

/// The sound settings: applied to the engine at once, and remembered between runs.
class SoundModel {
  SoundModel(this._engine, {this.file});

  final EngineApi _engine;
  final String? file;
  final StreamController<SoundSettings> _controller = StreamController<SoundSettings>.broadcast();
  SoundSettings settings = const SoundSettings();
  Timer? _saveTimer;

  Stream<SoundSettings> get changes => _controller.stream;

  /// Loads the remembered settings and applies them to the engine.
  Future<void> start() async {
    final path = file;
    if (path != null) {
      try {
        final f = File(path);
        if (await f.exists()) settings = SoundSettings.fromJson(jsonDecode(await f.readAsString()));
      } catch (_) {
        // A damaged file: start with the defaults.
      }
    }
    _apply();
  }

  /// Changes the settings: heard at once, saved a moment later (a slider being dragged does not write the disk).
  void update(SoundSettings next) {
    settings = next;
    _apply();
    if (!_controller.isClosed) _controller.add(next);
    _saveTimer?.cancel();
    _saveTimer = Timer(const Duration(milliseconds: 500), save);
  }

  void setPreset(EqPreset preset) => update(settings.copyWith(eq: List<double>.unmodifiable(preset.gains)));

  void setBand(int band, double gainDb) {
    final eq = List<double>.of(settings.eq);
    eq[band] = gainDb.clamp(-eqMaxGainDb, eqMaxGainDb).toDouble();
    update(settings.copyWith(eq: List<double>.unmodifiable(eq)));
  }

  void _apply() {
    _engine.soundCall(settings.toRequest());
  }

  /// Takes settings from a text (the sound file inside a restored backup), applies and saves them.
  Future<void> replaceFromText(String text) async {
    update(SoundSettings.fromJson(jsonDecode(text)));
    await save();
  }

  Future<void> _saveChain = Future<void>.value();

  /// Writes the settings. Saves queue up one after the other, so two never use the temporary file at once.
  Future<void> save() => _saveChain = _saveChain.then((_) => _writeFile());

  Future<void> _writeFile() async {
    final path = file;
    if (path == null) return;
    try {
      final temp = File('$path.tmp');
      // "request" is the apply request as text, for the playback service to apply with no app running.
      await temp.writeAsString(jsonEncode({...settings.toJson(), 'request': jsonEncode(settings.toRequest())}), flush: true);
      await temp.rename(path);
    } catch (_) {
      // Not being able to remember the sound is not worth interrupting the music for.
    }
  }

  void dispose() {
    _saveTimer?.cancel();
    _controller.close();
  }
}
