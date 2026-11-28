import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'engine/file_probe.dart';
import 'engine/lyric_engine.dart';

const _testFile = '/data/data/com.booker.lyric/files/long.mp3';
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

  @override
  void initState() {
    super.initState();
    _fileInfo = describeFile(_testFile);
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
    setState(() {
      _state = engine.state;
      _positionMs = engine.positionMs;
      _durationMs = engine.durationMs;
      _starvations = engine.starvations;
    });
  }

  Future<void> _play() async {
    final engine = _engine;
    if (engine == null) return;
    await _channel.invokeMethod<void>(
        'nowPlaying', {'title': 'Test track', 'artist': 'Lyric engine spike'});
    final watch = Stopwatch()..start();
    final code = engine.play(_testFile);
    watch.stop();
    setState(() {
      _fileInfo = describeFile(_testFile);
      _playCallTime = '${watch.elapsedMilliseconds} ms';
      _message = code == 0 ? 'Play requested' : 'Play failed ($code): ${engine.lastError}';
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

  static const _stateNames = ['idle', 'playing', 'paused', 'finished'];

  @override
  Widget build(BuildContext context) {
    final engine = _engine;
    return Scaffold(
      appBar: AppBar(title: const Text('Lyric engine spike')),
      body: Padding(
        padding: const EdgeInsets.all(24),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(_message, style: Theme.of(context).textTheme.titleMedium),
            const SizedBox(height: 8),
            Text(_fileInfo),
            const SizedBox(height: 16),
            Text('State: ${_stateNames[_state.clamp(0, 3)]}'),
            Text('Position: ${(_positionMs / 1000).toStringAsFixed(1)} / '
                '${(_durationMs / 1000).toStringAsFixed(1)} s'),
            Text('Underruns (starvations): $_starvations'),
            Text('lyric_play_uri call took: $_playCallTime'),
            const SizedBox(height: 24),
            Wrap(spacing: 12, runSpacing: 12, children: [
              FilledButton(onPressed: engine == null ? null : _play, child: const Text('Play')),
              OutlinedButton(onPressed: engine?.pause, child: const Text('Pause')),
              OutlinedButton(onPressed: engine?.resume, child: const Text('Resume')),
              OutlinedButton(
                  onPressed: engine == null ? null : () => engine.seekMs(10000),
                  child: const Text('Seek to 10 s')),
              OutlinedButton(onPressed: engine == null ? null : _stop, child: const Text('Stop')),
            ]),
          ],
        ),
      ),
    );
  }
}
