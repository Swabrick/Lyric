import 'dart:async';
import 'dart:io';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import '../engine/lyric_engine.dart';
import 'device_library.dart';

const _channel = MethodChannel('com.booker.lyric/playback');

/// Test screen for the library slice: ask for access, scan the phone, list the songs, play one.
class LibraryTestScreen extends StatefulWidget {
  const LibraryTestScreen({super.key, required this.engine});

  final LyricEngine engine;

  @override
  State<LibraryTestScreen> createState() => _LibraryTestScreenState();
}

class _LibraryTestScreenState extends State<LibraryTestScreen> {
  AudioAccess? _access;
  List<DeviceSong> _songs = const [];
  bool _scanning = false;
  String _info = 'Checking music access...';
  DeviceSong? _current;

  Timer? _poll;
  int _state = 0;
  int _positionMs = 0;
  int _durationMs = 0;
  bool _errorShown = false;

  @override
  void initState() {
    super.initState();
    _loadAccess();
    _poll = Timer.periodic(const Duration(milliseconds: 300), (_) => _tick());
  }

  @override
  void dispose() {
    _poll?.cancel();
    super.dispose();
  }

  Future<void> _loadAccess() async {
    final access = await DeviceLibrary.access();
    if (!mounted) return;
    setState(() {
      _access = access;
      _info = 'Music access: ${access.name}';
    });
  }

  Future<void> _requestAccess() async {
    final access = await DeviceLibrary.requestAccess();
    if (!mounted) return;
    setState(() {
      _access = access;
      _info = 'Music access: ${access.name}';
    });
  }

  Future<void> _scan() async {
    setState(() {
      _scanning = true;
      _info = 'Scanning...';
    });
    final watch = Stopwatch()..start();
    try {
      final songs = await DeviceLibrary.scan();
      watch.stop();
      if (!mounted) return;
      setState(() {
        _songs = songs;
        _info = 'Found ${songs.length} songs in ${watch.elapsedMilliseconds} ms';
      });
    } on PlatformException catch (e) {
      if (!mounted) return;
      setState(() => _info = 'Scan failed (${e.code}): ${e.message}');
    } finally {
      if (mounted) setState(() => _scanning = false);
    }
  }

  /// Can this app open the raw file paths the media index gives us? The engine needs plain paths for now.
  void _probeReadable() {
    final sample = _songs.take(200).toList();
    var ok = 0;
    String? firstFailure;
    for (final song in sample) {
      try {
        final file = File(song.path).openSync();
        try {
          file.readSync(3);
          ok++;
        } finally {
          file.closeSync();
        }
      } catch (e) {
        firstFailure ??= '${song.path}\n$e';
      }
    }
    setState(() {
      _info = 'Readable: $ok of ${sample.length}'
          '${firstFailure == null ? '' : '\nFirst failure: $firstFailure'}';
    });
  }

  void _tick() {
    if (!mounted) return;
    final engine = widget.engine;
    final state = engine.state;
    setState(() {
      _state = state;
      _positionMs = engine.positionMs;
      _durationMs = engine.durationMs;
    });
    if (state == LyricEngine.stateError) {
      if (!_errorShown) {
        _errorShown = true;
        _message('Could not play this song: ${engine.lastError}');
      }
    } else {
      _errorShown = false;
    }
  }

  Future<void> _play(DeviceSong song) async {
    final engine = widget.engine;
    _errorShown = false;
    final code = engine.play(song.path);
    if (code != 0) {
      // Refused at once (for example the file is gone). The song that was playing keeps playing.
      _message('Could not open "${song.title}": ${engine.lastError}');
      return;
    }
    await _channel.invokeMethod<void>('nowPlaying', {'title': song.title, 'artist': song.displayArtist});
    if (!mounted) return;
    setState(() => _current = song);
  }

  void _message(String text) {
    if (!mounted) return;
    ScaffoldMessenger.of(context)
      ..hideCurrentSnackBar()
      ..showSnackBar(SnackBar(content: Text(text)));
  }

  static String _clock(int ms) {
    final total = ms ~/ 1000;
    final seconds = (total % 60).toString().padLeft(2, '0');
    return '${total ~/ 60}:$seconds';
  }

  @override
  Widget build(BuildContext context) {
    final access = _access;
    final current = _current;
    final playing = _state == LyricEngine.statePlaying;
    return Scaffold(
      appBar: AppBar(title: const Text('Library test')),
      body: Column(
        children: [
          Padding(
            padding: const EdgeInsets.fromLTRB(16, 12, 16, 4),
            child: Align(alignment: Alignment.centerLeft, child: Text(_info)),
          ),
          Padding(
            padding: const EdgeInsets.symmetric(horizontal: 16, vertical: 8),
            child: Wrap(spacing: 12, runSpacing: 8, children: [
              if (access == AudioAccess.denied)
                FilledButton(onPressed: _requestAccess, child: const Text('Allow music access')),
              if (access == AudioAccess.blocked)
                FilledButton(onPressed: DeviceLibrary.openAppSettings, child: const Text('Open settings')),
              if (access == AudioAccess.granted)
                FilledButton(onPressed: _scanning ? null : _scan, child: const Text('Scan device')),
              if (_songs.isNotEmpty)
                OutlinedButton(onPressed: _probeReadable, child: const Text('Check first 200 files readable')),
            ]),
          ),
          const Divider(height: 1),
          Expanded(
            child: ListView.builder(
              itemCount: _songs.length,
              itemExtent: 64,
              itemBuilder: (context, index) {
                final song = _songs[index];
                final selected = current?.id == song.id;
                return ListTile(
                  selected: selected,
                  title: Text(song.title, maxLines: 1, overflow: TextOverflow.ellipsis),
                  subtitle: Text(
                    '${song.displayArtist} · ${song.displayAlbum}',
                    maxLines: 1,
                    overflow: TextOverflow.ellipsis,
                  ),
                  trailing: Text(_clock(song.durationMs)),
                  onTap: () => _play(song),
                );
              },
            ),
          ),
          if (current != null)
            Material(
              color: Theme.of(context).colorScheme.surfaceContainerHigh,
              child: Column(
                mainAxisSize: MainAxisSize.min,
                children: [
                  LinearProgressIndicator(
                    value: _durationMs > 0 ? (_positionMs / _durationMs).clamp(0.0, 1.0) : null,
                  ),
                  ListTile(
                    title: Text(current.title, maxLines: 1, overflow: TextOverflow.ellipsis),
                    subtitle: Text('${_clock(_positionMs)} / ${_clock(_durationMs)}'),
                    trailing: IconButton(
                      icon: Icon(playing ? Icons.pause : Icons.play_arrow),
                      onPressed: playing ? widget.engine.pause : widget.engine.resume,
                    ),
                  ),
                ],
              ),
            ),
        ],
      ),
    );
  }
}
