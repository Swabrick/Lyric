import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'engine/file_probe.dart';
import 'engine/lyric_engine.dart';
import 'library/core_library_screen.dart';
import 'library/library_test_screen.dart';

const _dir = '/data/data/com.booker.lyric/files';
const _goodFile = '$_dir/long.mp3';
const _missingFile = '$_dir/does-not-exist.mp3';
const _corruptFile = '$_dir/corrupt.mp3';
const _channel = MethodChannel('com.booker.lyric/playback');

void main() => runApp(const LyricSpikeApp());

class LyricSpikeApp extends StatelessWidget {
  const LyricSpikeApp({super.key});

  @override
  Widget build(BuildContext context) => MaterialApp(
        title: 'Lyric spike',
        theme: ThemeData.dark(useMaterial3: true),
        home: const SpikeScreen(),
      );
}

class SpikeScreen extends StatefulWidget {
  const SpikeScreen({super.key});

  @override
  State<SpikeScreen> createState() => _SpikeScreenState();
}

class _SpikeScreenState extends State<SpikeScreen> {
  LyricEngine? _engine;
  Timer? _poll;
  String _message = 'Starting...';
  String _fileInfo = '';
  int _state = 0;
  int _positionMs = 0;
  int _durationMs = 0;
  int _starvations = 0;
  String _playCallTime = '-';
  bool _errorShown = false;

  @override
  void initState() {
    super.initState();
    _fileInfo = describeFile(_goodFile);
    _init();
  }

  Future<void> _init() async {
    try {
      final address = await _channel.invokeMethod<int>('engine');
      _engine = LyricEngine.attach(address ?? 0);
      _message = 'Engine attached';
    } catch (e) {
      _message = 'Engine failed: $e';
    }
    _poll = Timer.periodic(const Duration(milliseconds: 250), (_) => _refresh());
    if (mounted) setState(() {});
  }

  void _refresh() {
    final engine = _engine;
    if (engine == null) return;
    final state = engine.state;
    setState(() {
      _state = state;
      _positionMs = engine.positionMs;
      _durationMs = engine.durationMs;
      _starvations = engine.starvations;
      if (state == LyricEngine.stateError) {
        // The file was accepted but never played. Say so once, with the engine's reason.
        if (!_errorShown) {
          _errorShown = true;
          _message = 'Could not open this song: ${engine.lastError}';
        }
      } else {
        _errorShown = false;
      }
    });
  }

  Future<void> _play(String path, String title) async {
    final engine = _engine;
    if (engine == null) return;
    await _channel.invokeMethod<void>(
        'nowPlaying', {'title': title, 'artist': 'Lyric engine spike'});
    _errorShown = false;
    final watch = Stopwatch()..start();
    final code = engine.play(path);
    watch.stop();
    setState(() {
      _fileInfo = describeFile(path);
      _playCallTime = '${watch.elapsedMilliseconds} ms';
      if (code == 0) {
        _message = 'Play requested';
      } else if (code == LyricEngine.errOpen) {
        _message = 'Could not open this song: ${engine.lastError}';
      } else {
        _message = 'Play failed ($code): ${engine.lastError}';
      }
    });
  }

  Future<void> _stop() async {
    _engine?.stop();
    await _channel.invokeMethod<void>('stopService');
  }

  @override
  void dispose() {
    _poll?.cancel();
    super.dispose();
  }

  static const _stateNames = ['idle', 'playing', 'paused', 'finished', 'error'];

  @override
  Widget build(BuildContext context) {
    final engine = _engine;
    return Scaffold(
      appBar: AppBar(title: const Text('Lyric engine spike')),
      body: SingleChildScrollView(
        padding: const EdgeInsets.all(24),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(_message, style: Theme.of(context).textTheme.titleMedium),
            const SizedBox(height: 8),
            Text(_fileInfo),
            const SizedBox(height: 16),
            Text('State: ${_stateNames[_state.clamp(0, 4)]}'),
            Text('Position: ${(_positionMs / 1000).toStringAsFixed(1)} / '
                '${(_durationMs / 1000).toStringAsFixed(1)} s'),
            Text('Underruns (starvations): $_starvations'),
            Text('lyric_play_uri call took: $_playCallTime'),
            const SizedBox(height: 24),
            Wrap(spacing: 12, runSpacing: 12, children: [
              FilledButton(
                  onPressed: engine == null ? null : () => _play(_goodFile, 'Test track'),
                  child: const Text('Play')),
              OutlinedButton(onPressed: engine?.pause, child: const Text('Pause')),
              OutlinedButton(onPressed: engine?.resume, child: const Text('Resume')),
              OutlinedButton(
                  onPressed: engine == null ? null : () => engine.seekMs(10000),
                  child: const Text('Seek to 10 s')),
              OutlinedButton(onPressed: engine == null ? null : _stop, child: const Text('Stop')),
            ]),
            const SizedBox(height: 24),
            Text('Failure tests', style: Theme.of(context).textTheme.titleSmall),
            const SizedBox(height: 8),
            Wrap(spacing: 12, runSpacing: 12, children: [
              OutlinedButton(
                  onPressed: engine == null ? null : () => _play(_missingFile, 'Missing file'),
                  child: const Text('Play missing file')),
              OutlinedButton(
                  onPressed: engine == null ? null : () => _play(_corruptFile, 'Corrupt file'),
                  child: const Text('Play corrupt file')),
            ]),
            const SizedBox(height: 24),
            FilledButton.tonal(
              onPressed: engine == null
                  ? null
                  : () => Navigator.of(context).push(MaterialPageRoute<void>(
                        builder: (_) => LibraryTestScreen(engine: engine),
                      )),
              child: const Text('Library test'),
            ),
            const SizedBox(height: 12),
            FilledButton.tonal(
              onPressed: engine == null
                  ? null
                  : () => Navigator.of(context).push(MaterialPageRoute<void>(
                        builder: (_) => CoreLibraryScreen(engine: engine),
                      )),
              child: const Text('Core library test'),
            ),
          ],
        ),
      ),
    );
  }
}
