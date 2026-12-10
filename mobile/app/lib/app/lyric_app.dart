import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import '../ui/screens/shell_screen.dart';
import '../ui/theme.dart';
import 'services.dart';

/// The root: starts the engine and the services behind a quiet splash, then shows the tabs. It also tells the
/// player when the app goes to the background, so nothing is polled while the screen is off.
class LyricApp extends StatefulWidget {
  const LyricApp({super.key});

  @override
  State<LyricApp> createState() => _LyricAppState();
}

class _LyricAppState extends State<LyricApp> with WidgetsBindingObserver {
  final GlobalKey<ScaffoldMessengerState> _messenger = GlobalKey<ScaffoldMessengerState>();
  AppServices? _services;
  String? _error;
  StreamSubscription<String>? _toasts;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    SystemChrome.setSystemUIOverlayStyle(
      SystemUiOverlayStyle.light.copyWith(
        statusBarColor: Colors.transparent,
        systemNavigationBarColor: Tk.bg,
        systemNavigationBarIconBrightness: Brightness.light,
      ),
    );
    _boot();
  }

  Future<void> _boot() async {
    try {
      final services = await AppServices.create();
      if (!mounted) {
        services.dispose();
        return;
      }
      _toasts = services.player.messages.listen((message) {
        _messenger.currentState
          ?..hideCurrentSnackBar()
          ..showSnackBar(SnackBar(content: Text(message)));
      });
      setState(() => _services = services);
      // Pick up songs added since last time, but only if the user asked Lyric to look for music on this phone
      // (Settings, Library). A phone that already has songs counts as having asked. A failure here is not fatal.
      var songs = 0;
      try {
        songs = services.library.counts().songs;
      } catch (_) {}
      if (services.prefs.resolveLocalMusic(songsInLibrary: songs)) {
        unawaited(services.scanner.scanIfAllowed().catchError((Object _) {}));
      }
    } catch (e) {
      if (mounted) setState(() => _error = '$e');
    }
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    _services?.player.setForeground(state == AppLifecycleState.resumed);
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _toasts?.cancel();
    _services?.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final services = _services;
    final app = MaterialApp(
      title: 'Lyric',
      debugShowCheckedModeBanner: false,
      theme: buildTheme(),
      scaffoldMessengerKey: _messenger,
      home: services == null ? _Splash(error: _error) : const ShellScreen(),
    );
    // The scope sits above the app so that pushed screens (which are not under `home`) can reach it too.
    return services == null ? app : ServicesScope(services: services, child: app);
  }
}

class _Splash extends StatelessWidget {
  const _Splash({this.error});

  final String? error;

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      body: Center(
        child: Padding(
          padding: const EdgeInsets.all(Tk.xxxl),
          child: Column(
            mainAxisSize: MainAxisSize.min,
            children: [
              const Text('L Y R I C', style: Tx.overline),
              const SizedBox(height: Tk.xl),
              if (error == null)
                const SizedBox(
                  width: 22,
                  height: 22,
                  child: CircularProgressIndicator(strokeWidth: 2, color: Tk.accent),
                )
              else
                Text(
                  "Lyric could not start.\n$error",
                  textAlign: TextAlign.center,
                  style: Tx.meta.copyWith(color: Tk.error),
                ),
            ],
          ),
        ),
      ),
    );
  }
}
