import 'dart:async';
import 'dart:convert';
import 'dart:io';

import 'engine_api.dart';
import 'library_api.dart';
import 'lyrics_model.dart';
import 'models.dart';

/// What is remembered between runs: the list being played, the song, where it was, and the switches.
class SavedPlayback {
  const SavedPlayback({
    required this.track,
    required this.positionMs,
    required this.shuffle,
    required this.repeat,
    this.context,
  });

  final Track track;
  final int positionMs;
  final bool shuffle;
  final int repeat;

  /// The request that started the list (without `start` and `shuffle`), or null for a single song.
  final Map<String, Object?>? context;

  Map<String, Object?> toJson() => {
        'track': track.toJson(),
        'positionMs': positionMs,
        'shuffle': shuffle,
        'repeat': repeat,
        'context': context,
        // The request that starts this song in its list, as text: the playback service reads it with no app running
        // (lyric_resume_saved) and needs no knowledge of the Dart side.
        'resumeRequest': jsonEncode({
          ...(context ?? {'kind': 'paths', 'paths': [track.path]}),
          'start': track.path,
        }),
      };

  static SavedPlayback? fromJson(Object? decoded) {
    if (decoded is! Map) return null;
    final m = decoded.cast<String, Object?>();
    final trackJson = m['track'];
    if (trackJson is! Map) return null;
    final track = Track.fromJson(trackJson.cast<String, Object?>());
    if (track.path.isEmpty) return null;
    final context = m['context'];
    return SavedPlayback(
      track: track,
      positionMs: (m['positionMs'] as num?)?.toInt() ?? 0,
      shuffle: m['shuffle'] == true,
      repeat: (m['repeat'] as num?)?.toInt() ?? 0,
      context: context is Map ? context.cast<String, Object?>() : null,
    );
  }
}

/// Everything the player screens need: the state of playback as a stream, and the commands. It polls the
/// native engine (cheaply, and not at all while the app is in the background), remembers what was playing so the
/// next launch can pick up where it left off, and is the one place that turns a failed call into a sentence.
class PlayerModel {
  PlayerModel(this._engine, {this.library, this.stateFile});

  final EngineApi _engine;
  final LibraryApi? library;

  /// Where the last playback is remembered; null disables remembering.
  final String? stateFile;

  final StreamController<PlayerSnapshot> _snapshots = StreamController<PlayerSnapshot>.broadcast();
  final StreamController<String> _messages = StreamController<String>.broadcast();

  PlayerSnapshot latest = const PlayerSnapshot();

  Stream<PlayerSnapshot> get snapshots => _snapshots.stream;

  /// The path of the audible song and whether it is playing; changes only when one of those changes. Lists use
  /// it to mark their playing row without rebuilding on every position tick.
  Stream<(String?, bool)> get nowPlaying => _snapshots.stream.map((s) => (s.track?.path, s.isPlaying)).distinct();

  (String?, bool) get nowPlayingNow => (latest.track?.path, latest.isPlaying);

  /// Short messages for a toast ("Can't play this song").
  Stream<String> get messages => _messages.stream;

  Timer? _timer;
  Timer? _seekTimer;
  bool _foreground = true;
  bool _fast = false;
  bool _disposed = false;
  bool _errorReported = false;
  String _lastSavedPath = '';
  int _lastSaveAtMs = 0;
  int _lastState = 0;

  /// The list being played, as the request that started it (without `start`/`shuffle`).
  Map<String, Object?>? _context;

  /// Remembered from the last run while the engine is idle.
  SavedPlayback? _saved;

  // ---- lifecycle ----

  /// Loads what was playing last time, then starts polling.
  Future<void> start() async {
    await _restore();
    poll();
    _schedule();
  }

  void dispose() {
    _disposed = true;
    _timer?.cancel();
    _seekTimer?.cancel();
    _snapshots.close();
    _messages.close();
    _private.close();
  }

  /// The app moved to the background (false) or came back (true). Nothing is polled in the background.
  void setForeground(bool foreground) {
    if (_foreground == foreground) return;
    _foreground = foreground;
    if (foreground) {
      poll();
      _schedule();
    } else {
      _save();
      _timer?.cancel();
    }
  }

  /// A screen that shows a moving seek bar asks for faster updates while it is open.
  void setFastUpdates(bool fast) {
    if (_fast == fast) return;
    _fast = fast;
    _schedule();
  }

  void _schedule() {
    _timer?.cancel();
    if (_disposed || !_foreground) return;
    final ms = _fast ? 120 : (latest.isPlaying ? 400 : 1000);
    _timer = Timer(Duration(milliseconds: ms), () {
      poll();
      _schedule();
    });
  }

  // ---- reading the engine ----

  /// Reads the engine once and announces the result when it changed.
  void poll() {
    if (_disposed) return;
    final state = _engine.state;
    final info = _engine.currentTrack();

    PlayerSnapshot next;
    if (info.isNotEmpty) {
      _saved = null;
      final track = Track.fromJson(info);
      next = PlayerSnapshot(
        track: track,
        state: state,
        positionMs: _engine.positionMs,
        durationMs: _engine.durationMs > 0 ? _engine.durationMs : track.durationMs,
        shuffle: info['shuffle'] == true,
        repeat: (info['repeat'] as num?)?.toInt() ?? 0,
        hasNext: info['hasNext'] == true,
        hasPrevious: info['hasPrevious'] == true,
        contextKey: info['context'] is String ? info['context']! as String : '',
      );
    } else if (_saved != null) {
      final saved = _saved!;
      next = PlayerSnapshot(
        track: saved.track,
        state: 2,
        positionMs: saved.positionMs,
        durationMs: saved.track.durationMs,
        shuffle: _engine.shuffle,
        repeat: _engine.repeat,
        restored: true,
      );
    } else {
      next = PlayerSnapshot(shuffle: _engine.shuffle, repeat: _engine.repeat);
    }

    if (state == 4) {
      if (!_errorReported) {
        _errorReported = true;
        _messages.add("Can't play this song");
      }
    } else {
      _errorReported = false;
    }

    final changedSong = next.track?.path != latest.track?.path;
    if (next != latest) {
      latest = next;
      if (!_snapshots.isClosed) _snapshots.add(next);
    }
    _maybeSave(next, changedSong, state);
    _lastState = state;
  }

  void _maybeSave(PlayerSnapshot s, bool changedSong, int state) {
    if (s.restored || s.track == null) return;
    final now = DateTime.now().millisecondsSinceEpoch;
    final paused = _lastState == 1 && state != 1;
    if (changedSong || paused || (s.isPlaying && now - _lastSaveAtMs > 5000)) {
      _save();
    }
  }

  // ---- commands ----

  /// Plays a list. Returns null when it started, otherwise a sentence for a toast.
  String? playContext(Map<String, Object?> request) {
    final code = _engine.playContext(request);
    if (code != 0) {
      final reason = _engine.lastError;
      return reason.isEmpty ? "Can't play that" : reason;
    }
    _saved = null;
    _context = Map<String, Object?>.from(request)
      ..remove('start')
      ..remove('shuffle');
    _errorReported = false;
    poll();
    _schedule();
    return null;
  }

  /// Plays `tracks` (a list on screen: search results, a shelf) starting at `start`.
  String? playTracks(List<Track> tracks, Track start, {int shuffle = -1}) => playContext({
        'kind': 'paths',
        'paths': tracks.map((t) => t.path).toList(),
        'start': start.path,
        'shuffle': shuffle,
      });

  /// Shuffles the whole library from a random song.
  String? shuffleLibrary() => playContext({'kind': 'library', 'shuffle': 1});

  /// Play/pause. From the remembered song of the last run it starts that song again at its position.
  String? togglePlay() {
    final s = latest;
    if (s.restored) return _resumeRestored();
    switch (s.state) {
      case 1:
        _engine.pause();
      case 2:
        _engine.resume();
      case 3:
        final path = s.track?.path;
        if (path != null) {
          return playContext({...(_context ?? _single(path)), 'start': path});
        }
      default:
        break;
    }
    poll();
    _schedule();
    return null;
  }

  Map<String, Object?> _single(String path) => {
        'kind': 'paths',
        'paths': [path],
      };

  String? _resumeRestored() {
    final saved = _saved;
    if (saved == null) return null;
    _engine.shuffle = saved.shuffle;
    _engine.repeat = saved.repeat;
    final base = saved.context ?? _single(saved.track.path);
    var error = playContext({...base, 'start': saved.track.path});
    if (error != null && saved.context != null) {
      // The list is gone (a deleted playlist, a removed song): play the song alone.
      error = playContext({..._single(saved.track.path), 'start': saved.track.path});
    }
    if (error == null && saved.positionMs > 3000) {
      _seekAfterStart(saved.positionMs);
    }
    return error;
  }

  // The engine needs a moment before it accepts a seek in a song it has just started.
  void _seekAfterStart(int positionMs) {
    _seekTimer?.cancel();
    var tries = 0;
    void attempt() {
      if (_disposed) return;
      tries++;
      final code = _engine.seekMs(positionMs);
      if (code != 0 && tries < 4) {
        _seekTimer = Timer(const Duration(milliseconds: 350), attempt);
      } else {
        poll();
      }
    }

    _seekTimer = Timer(const Duration(milliseconds: 350), attempt);
  }

  void next() {
    if (latest.restored) return;
    _engine.next();
    poll();
  }

  void previous() {
    if (latest.restored) {
      seekTo(0);
      return;
    }
    _engine.previous();
    poll();
  }

  void seekTo(int positionMs) {
    final ms = positionMs < 0 ? 0 : positionMs;
    final saved = _saved;
    if (latest.restored && saved != null) {
      _saved = SavedPlayback(
        track: saved.track,
        positionMs: ms,
        shuffle: saved.shuffle,
        repeat: saved.repeat,
        context: saved.context,
      );
    } else {
      _engine.seekMs(ms);
    }
    poll();
  }

  void toggleShuffle() {
    _engine.shuffle = !_engine.shuffle;
    poll();
  }

  /// Off, then all, then one.
  void cycleRepeat() {
    _engine.repeat = (_engine.repeat + 1) % 3;
    poll();
  }

  /// Likes or unlikes a song. Returns a sentence for a toast when the core refused.
  String? toggleLike(Track track) {
    final api = library;
    if (api == null) return null;
    try {
      api.setLiked(track.path, !track.liked);
    } on LibraryException catch (e) {
      return e.message;
    }
    poll();
    return null;
  }

  // ---- the queue ----

  void playNext(Track track) => _engine.queueCall({'op': 'play_next', 'path': track.path});

  void addToQueue(Track track) => _engine.queueCall({'op': 'add', 'path': track.path});

  /// The songs waiting after the audible one, with their tags.
  List<Track> upcoming() {
    final answer = _engine.queueCall({'op': 'list'});
    final list = answer['upcoming'];
    if (list is! List) return const <Track>[];
    return list.map((e) => Track.fromJson((e as Map).cast<String, Object?>())).toList();
  }

  bool removeUpcoming(int index) => _engine.queueCall({'op': 'remove', 'index': index})['ok'] == true;

  bool jumpToUpcoming(int index) {
    final ok = _engine.queueCall({'op': 'jump', 'index': index})['ok'] == true;
    poll();
    return ok;
  }

  // ---- private session ----

  bool get privateSession => _engine.privateSession;

  final StreamController<bool> _private = StreamController<bool>.broadcast();

  /// Changes when a private session starts or ends.
  Stream<bool> get privateChanges => _private.stream;

  /// While on, nothing is learned from what plays. It ends when the app is closed.
  set privateSession(bool on) {
    _engine.privateSession = on;
    if (!_private.isClosed) _private.add(on);
  }

  // ---- lyrics and the sleep timer ----

  /// The lyrics of a song (a quick read of the file's tags and the .lrc beside it).
  LyricsData lyricsFor(String path) {
    try {
      return LyricsData.fromJson(_engine.lyricsFor(path));
    } catch (_) {
      return LyricsData.none;
    }
  }

  SleepInfo sleepInfo() => SleepInfo.fromJson(_engine.sleepCall({'op': 'get'}));

  /// Stops the music after [minutes] (fading out over the last 20 seconds).
  SleepInfo setSleepTimer(int minutes) =>
      SleepInfo.fromJson(_engine.sleepCall({'op': 'set', 'seconds': minutes * 60}));

  SleepInfo sleepAtEndOfSong() => SleepInfo.fromJson(_engine.sleepCall({'op': 'end_of_song'}));

  SleepInfo extendSleep(int minutes) =>
      SleepInfo.fromJson(_engine.sleepCall({'op': 'extend', 'seconds': minutes * 60}));

  SleepInfo cancelSleep() => SleepInfo.fromJson(_engine.sleepCall({'op': 'cancel'}));

  // ---- remembering ----

  Future<void> _restore() async {
    final path = stateFile;
    if (path == null) return;
    try {
      final file = File(path);
      if (!await file.exists()) return;
      final saved = SavedPlayback.fromJson(jsonDecode(await file.readAsString()));
      if (saved == null) return;
      _saved = saved;
      _context = saved.context;
      _engine.shuffle = saved.shuffle;
      _engine.repeat = saved.repeat;
    } catch (_) {
      // A damaged file is simply ignored: the app starts with nothing remembered.
    }
  }

  void _save() {
    final path = stateFile;
    final s = latest;
    if (path == null || s.track == null || s.restored || _disposed) return;
    _lastSaveAtMs = DateTime.now().millisecondsSinceEpoch;
    _lastSavedPath = s.track!.path;
    final saved = SavedPlayback(
      track: s.track!,
      positionMs: s.positionMs,
      shuffle: s.shuffle,
      repeat: s.repeat,
      context: _context,
    );
    final text = jsonEncode(saved.toJson());
    // Write to a temporary file and rename, so a kill in the middle never leaves half a file. Saves queue up one
    // after the other so two never use the temporary file at once.
    _writeChain = _writeChain.then((_) async {
      try {
        final temp = File('$path.tmp');
        await temp.writeAsString(text, flush: true);
        await temp.rename(path);
      } catch (_) {
        // Not being able to remember is not worth interrupting the music.
      }
    });
  }

  Future<void> _writeChain = Future<void>.value();

  /// For tests: completes when every save so far has finished.
  Future<void> get savesDone => _writeChain;

  /// For tests: the path of the song last written to the state file.
  String get lastSavedPath => _lastSavedPath;
}
