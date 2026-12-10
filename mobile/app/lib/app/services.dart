import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import '../core/backup_model.dart';
import '../core/library_api.dart';
import '../core/lyric_scope.dart';
import '../core/player_model.dart';
import '../core/sound_model.dart';
import '../core/ui_prefs.dart';
import '../engine/lyric_engine.dart';
import 'art_cache.dart';
import 'scanner.dart';

/// The app's long-lived parts, created once at start-up and handed to every screen through [ServicesScope].
class AppServices {
  AppServices._({
    required this.engine,
    required this.library,
    required this.player,
    required this.sound,
    required this.backup,
    required this.art,
    required this.scanner,
    required this.prefs,
    required this.scope,
  });

  final LyricEngine engine;
  final LibraryApi library;
  final PlayerModel player;
  final SoundModel sound;
  final BackupService backup;
  final ArtCache art;
  final LibraryScanner scanner;

  /// The small interface choices: pins, the opt-in to look for music on the phone, the profile name.
  final UiPrefs prefs;

  /// Where Lyric's own music lives; everything else on the phone is shown in Downloads.
  final LyricScope scope;

  static const _channel = MethodChannel('com.booker.lyric/playback');
  static const _filesDir = '/data/data/com.booker.lyric/files';

  /// Starts the playback service, attaches to the engine it owns, and builds everything on top.
  static Future<AppServices> create() async {
    final address = await _channel.invokeMethod<int>('engine');
    if (address == null || address == 0) {
      throw StateError('The playback engine did not start');
    }
    final engine = LyricEngine.attach(address);
    final library = LibraryApi(engine);
    final player = PlayerModel(engine, library: library, stateFile: '$_filesDir/playback.json');
    final sound = SoundModel(engine, file: '$_filesDir/sound.json');
    final backupDir = await _channel.invokeMethod<String>('backupDir') ?? '$_filesDir/backups';
    final backup = BackupService(
      engine,
      library,
      directory: backupDir,
      soundFile: '$_filesDir/sound.json',
      onSoundRestored: sound.replaceFromText,
    );
    final services = AppServices._(
      engine: engine,
      library: library,
      player: player,
      sound: sound,
      backup: backup,
      art: ArtCache(),
      scanner: LibraryScanner(engine, library),
      prefs: UiPrefs('$_filesDir/ui_prefs.json'),
      scope: const LyricScope('$_filesDir/Lyric'),
    );
    await sound.start();
    await player.start();
    return services;
  }

  void dispose() {
    player.dispose();
    sound.dispose();
    scanner.dispose();
    prefs.dispose();
    library.dispose();
  }
}

class ServicesScope extends InheritedWidget {
  const ServicesScope({super.key, required this.services, required super.child});

  final AppServices services;

  static AppServices of(BuildContext context) {
    final scope = context.dependOnInheritedWidgetOfExactType<ServicesScope>();
    assert(scope != null, 'No ServicesScope above this widget');
    return scope!.services;
  }

  @override
  bool updateShouldNotify(ServicesScope oldWidget) => services != oldWidget.services;
}

extension ServicesContext on BuildContext {
  AppServices get services => ServicesScope.of(this);
}
