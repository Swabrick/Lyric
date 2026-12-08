import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import '../engine/lyric_engine.dart';
import 'device_library.dart';

/// One song as the core's library database stores it.
class CoreSong {
  const CoreSong({
    required this.id,
    required this.path,
    required this.title,
    required this.artist,
    required this.album,
    required this.durationMs,
    required this.trackNumber,
  });

  factory CoreSong.fromJson(Map<String, Object?> j) => CoreSong(
        id: (j['id'] as num?)?.toInt() ?? 0,
        path: (j['path'] as String?) ?? '',
        title: (j['title'] as String?) ?? '',
        artist: (j['artist'] as String?) ?? '',
        album: (j['album'] as String?) ?? '',
        durationMs: (j['durationMs'] as num?)?.toInt() ?? 0,
        trackNumber: (j['trackNumber'] as num?)?.toInt() ?? 0,
      );

  final int id;
  final String path;
  final String title;
  final String artist;
  final String album;
  final int durationMs;
  final int trackNumber;

  String get displayArtist => artist.isEmpty ? 'Unknown artist' : artist;
  String get displayAlbum => album.isEmpty ? 'Unknown album' : album;
}

/// Test screen for the core library: scan the phone into the database, list it a page at a time, play a song.
class CoreLibraryScreen extends StatefulWidget {
  const CoreLibraryScreen({super.key, required this.engine});

  final LyricEngine engine;

  @override
  State<CoreLibraryScreen> createState() => _CoreLibraryScreenState();
}

class _CoreLibraryScreenState extends State<CoreLibraryScreen> {
  static const _pageSize = 200;

  AudioAccess? _access;
  int _total = 0;
  bool _dbOpen = true;
  final Map<int, CoreSong> _rows = {};
  final Set<int> _pages = {};
  int _lastPageMicros = 0;

  bool _scanning = false;
  bool _coreRunning = false;
  int _processed = 0;
  int _listed = 0;
  String _result = '';

  // The audible song as the core reports it (follows the queue by itself).
  Map<String, Object?> _track = const {};
  Timer? _poll;
  DateTime _fastUntil = DateTime.fromMillisecondsSinceEpoch(0);
  int _state = 0;
  int _positionMs = 0;
  int _durationMs = 0;
  bool _errorShown = false;
  bool _shuffle = false;
  int _repeat = 0; // 0 off, 1 all, 2 one

  @override
  void initState() {
    super.initState();
    _reload();
    _loadAccess();
    _scheduleTick();
  }

  @override
  void dispose() {
    _poll?.cancel();
    super.dispose();
  }

  Future<void> _loadAccess() async {
    final access = await DeviceLibrary.access();
    if (mounted) setState(() => _access = access);
  }

  Future<void> _requestAccess() async {
    final access = await DeviceLibrary.requestAccess();
    if (mounted) setState(() => _access = access);
  }

  void _reload() {
    final count = widget.engine.libraryCount;
    setState(() {
      _dbOpen = count >= 0;
      _total = count < 0 ? 0 : count;
      _rows.clear();
      _pages.clear();
    });
  }

  Future<void> _scan() async {
    setState(() {
      _scanning = true;
      _result = '';
      _processed = 0;
      _listed = 0;
    });
    try {
      final summary = await DeviceLibrary.scanIntoCore();
      if (!mounted) return;
      _result = switch (summary.code) {
        0 => summary.toString(),
        7 => 'A scan is already running',
        _ => 'Scan failed (code ${summary.code}): ${widget.engine.lastError}',
      };
    } on PlatformException catch (e) {
      _result = 'Scan failed (${e.code}): ${e.message}';
    } finally {
      if (mounted) {
        _scanning = false;
        _reload();
      }
    }
  }

  /// Looks at the engine every 250 ms, and every 40 to 50 ms while a change is expected (a button was just
  /// pressed, or the song is in its last seconds), so the title changes when the sound does.
  void _scheduleTick() {
    _poll?.cancel();
    _poll = Timer(_nextDelay(), () {
      _tick();
      if (mounted) _scheduleTick();
    });
  }

  Duration _nextDelay() {
    if (DateTime.now().isBefore(_fastUntil)) return const Duration(milliseconds: 40);
    if (_state == LyricEngine.statePlaying && _durationMs > 0 && _durationMs - _positionMs < 4000) {
      return const Duration(milliseconds: 50);
    }
    return const Duration(milliseconds: 250);
  }

  /// A command was just sent: refresh now, then keep a close watch for a moment.
  void _burst() {
    _fastUntil = DateTime.now().add(const Duration(milliseconds: 1500));
    _tick();
    _scheduleTick();
  }

  void _tick() {
    if (!mounted) return;
    final engine = widget.engine;
    final state = engine.state;
    setState(() {
      _state = state;
      _positionMs = engine.positionMs;
      _durationMs = engine.durationMs;
      _coreRunning = engine.scanRunning;
      _processed = engine.scanProcessed;
      _listed = engine.scanTotal;
      _track = engine.currentTrack();
      _shuffle = engine.shuffle;
      _repeat = engine.repeat;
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

  /// The song at [index], reading its page from the database the first time it is needed.
  CoreSong? _rowAt(int index) {
    final cached = _rows[index];
    if (cached != null) return cached;
    final page = index ~/ _pageSize;
    if (_pages.add(page)) {
      final watch = Stopwatch()..start();
      final data = widget.engine.libraryPage(page * _pageSize, _pageSize);
      watch.stop();
      _lastPageMicros = watch.elapsedMicroseconds;
      final tracks = (data['tracks'] as List).cast<Map<String, Object?>>();
      for (var i = 0; i < tracks.length; i++) {
        _rows[page * _pageSize + i] = CoreSong.fromJson(tracks[i]);
      }
    }
    return _rows[index];
  }

  void _play(CoreSong song) {
    final engine = widget.engine;
    _errorShown = false;
    // Plays the whole library from this song: the songs after it follow, gaplessly.
    final code = engine.playLibrary(song.path);
    if (code != 0) {
      // Refused at once (for example the file is gone). The song that was playing keeps playing.
      _message('Could not open "${song.title}": ${engine.lastError}');
    } else {
      _burst();
    }
  }

  void _message(String text) {
    if (!mounted) return;
    ScaffoldMessenger.of(context)
      ..hideCurrentSnackBar()
      ..showSnackBar(SnackBar(content: Text(text)));
  }

  /// "Artist · 0:42 / 3:10 · shuffle · repeat all"
  String _nowPlayingLine() {
    final artist = ((_track['artist'] as String?) ?? '').isEmpty ? 'Unknown artist' : _track['artist'] as String;
    final modes = [
      if (_shuffle) 'shuffle',
      if (_repeat == 1) 'repeat all',
      if (_repeat == 2) 'repeat one',
    ];
    final suffix = modes.isEmpty ? '' : ' · ${modes.join(' · ')}';
    return '$artist · ${_clock(_positionMs)} / ${_clock(_durationMs)}$suffix';
  }

  void _toggleShuffle() {
    widget.engine.shuffle = !_shuffle;
    _burst();
  }

  void _cycleRepeat() {
    widget.engine.repeat = (_repeat + 1) % 3;
    _burst();
  }

  void _shuffleAll() {
    _errorShown = false;
    final code = widget.engine.shuffleAll();
    if (code != 0) {
      _message('Could not start shuffle: ${widget.engine.lastError}');
    } else {
      _burst();
    }
  }

  static String _clock(int ms) {
    final total = ms ~/ 1000;
    return '${total ~/ 60}:${(total % 60).toString().padLeft(2, '0')}';
  }

  @override
  Widget build(BuildContext context) {
    final access = _access;
    final trackPath = (_track['path'] as String?) ?? '';
    final hasTrack = trackPath.isNotEmpty;
    final playing = _state == LyricEngine.statePlaying;
    final progress = _listed > 0 ? (_processed / _listed).clamp(0.0, 1.0) : null;
    return Scaffold(
      appBar: AppBar(title: const Text('Core library test')),
      body: Column(
        children: [
          Padding(
            padding: const EdgeInsets.fromLTRB(16, 12, 16, 4),
            child: Align(
              alignment: Alignment.centerLeft,
              child: Text(_dbOpen
                  ? 'Library database: $_total songs'
                      '${_lastPageMicros > 0 ? '  (last page read: ${(_lastPageMicros / 1000).toStringAsFixed(1)} ms)' : ''}'
                  : 'The library database is not open'),
            ),
          ),
          Padding(
            padding: const EdgeInsets.symmetric(horizontal: 16, vertical: 8),
            child: Wrap(spacing: 12, runSpacing: 8, children: [
              if (access != null && access != AudioAccess.granted)
                FilledButton(
                  onPressed: access == AudioAccess.blocked ? DeviceLibrary.openAppSettings : _requestAccess,
                  child: Text(access == AudioAccess.blocked ? 'Open settings' : 'Allow music access'),
                ),
              if (access == AudioAccess.granted)
                FilledButton(
                  onPressed: (_scanning || !_dbOpen) ? null : _scan,
                  child: const Text('Scan into library'),
                ),
              if (_dbOpen && _total > 0)
                OutlinedButton.icon(
                  onPressed: _shuffleAll,
                  icon: const Icon(Icons.shuffle),
                  label: const Text('Shuffle all'),
                ),
              if (_scanning && _coreRunning)
                OutlinedButton(onPressed: widget.engine.cancelScan, child: const Text('Cancel')),
            ]),
          ),
          if (_scanning)
            Padding(
              padding: const EdgeInsets.fromLTRB(16, 4, 16, 8),
              child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
                LinearProgressIndicator(value: _coreRunning ? progress : null),
                const SizedBox(height: 4),
                Text(_coreRunning ? 'Reading tags: $_processed of $_listed' : 'Listing music...'),
              ]),
            ),
          if (_result.isNotEmpty)
            Padding(
              padding: const EdgeInsets.fromLTRB(16, 4, 16, 8),
              child: Align(alignment: Alignment.centerLeft, child: Text(_result)),
            ),
          const Divider(height: 1),
          Expanded(
            child: ListView.builder(
              itemCount: _total,
              itemExtent: 64,
              itemBuilder: (context, index) {
                final song = _rowAt(index);
                if (song == null) return const SizedBox.shrink();
                return ListTile(
                  selected: hasTrack && trackPath == song.path,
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
          if (hasTrack)
            Material(
              color: Theme.of(context).colorScheme.surfaceContainerHigh,
              child: Column(
                mainAxisSize: MainAxisSize.min,
                children: [
                  LinearProgressIndicator(
                    value: _durationMs > 0 ? (_positionMs / _durationMs).clamp(0.0, 1.0) : null,
                  ),
                  ListTile(
                    title: Text(
                      (_track['title'] as String?) ?? '',
                      maxLines: 1,
                      overflow: TextOverflow.ellipsis,
                    ),
                    subtitle: Text(_nowPlayingLine()),
                    trailing: Row(mainAxisSize: MainAxisSize.min, children: [
                      IconButton(
                        icon: const Icon(Icons.skip_previous),
                        onPressed: () {
                          widget.engine.previous();
                          _burst();
                        },
                      ),
                      IconButton(
                        icon: Icon(playing ? Icons.pause : Icons.play_arrow),
                        onPressed: playing ? widget.engine.pause : widget.engine.resume,
                      ),
                      IconButton(
                        icon: const Icon(Icons.skip_next),
                        onPressed: () {
                          widget.engine.next();
                          _burst();
                        },
                      ),
                    ]),
                  ),
                  Row(mainAxisAlignment: MainAxisAlignment.center, children: [
                    IconButton(
                      tooltip: 'Shuffle',
                      isSelected: _shuffle,
                      icon: const Icon(Icons.shuffle),
                      selectedIcon: const Icon(Icons.shuffle_on_outlined),
                      onPressed: _toggleShuffle,
                    ),
                    const SizedBox(width: 24),
                    IconButton(
                      tooltip: 'Repeat',
                      icon: Icon(_repeat == 2
                          ? Icons.repeat_one_on_outlined
                          : _repeat == 1
                              ? Icons.repeat_on_outlined
                              : Icons.repeat),
                      onPressed: _cycleRepeat,
                    ),
                  ]),
                ],
              ),
            ),
        ],
      ),
    );
  }
}
