import 'dart:convert';
import 'dart:ffi' as ffi;

import 'package:ffi/ffi.dart';

import '../core/engine_api.dart';

/// Thin Dart wrapper over the C interface in lyric_c.h (mobile/core/include).
/// The engine itself is created natively and shared with the playback service,
/// so this class only attaches to it. Hand-written for now; the TRD generates this
/// with ffigen later.
class LyricEngine implements EngineApi {
  LyricEngine._(this._lib, this._handle) {
    _playUri = _lib.lookupFunction<
        ffi.Int32 Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>),
        int Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>)>('lyric_play_uri');
    _pause = _lib.lookupFunction<ffi.Void Function(ffi.Pointer<ffi.Void>),
        void Function(ffi.Pointer<ffi.Void>)>('lyric_pause');
    _resume = _lib.lookupFunction<ffi.Void Function(ffi.Pointer<ffi.Void>),
        void Function(ffi.Pointer<ffi.Void>)>('lyric_resume');
    _stop = _lib.lookupFunction<ffi.Void Function(ffi.Pointer<ffi.Void>),
        void Function(ffi.Pointer<ffi.Void>)>('lyric_stop');
    _seekMs = _lib.lookupFunction<
        ffi.Int32 Function(ffi.Pointer<ffi.Void>, ffi.Int64),
        int Function(ffi.Pointer<ffi.Void>, int)>('lyric_seek_ms');
    _getState = _lib.lookupFunction<ffi.Int32 Function(ffi.Pointer<ffi.Void>),
        int Function(ffi.Pointer<ffi.Void>)>('lyric_get_state');
    _getPositionMs = _lib.lookupFunction<
        ffi.Int64 Function(ffi.Pointer<ffi.Void>),
        int Function(ffi.Pointer<ffi.Void>)>('lyric_get_position_ms');
    _getDurationMs = _lib.lookupFunction<
        ffi.Int64 Function(ffi.Pointer<ffi.Void>),
        int Function(ffi.Pointer<ffi.Void>)>('lyric_get_duration_ms');
    _getStarvations = _lib.lookupFunction<
        ffi.Uint64 Function(ffi.Pointer<ffi.Void>),
        int Function(ffi.Pointer<ffi.Void>)>('lyric_get_starvations');
    _getErrorCode = _lib.lookupFunction<ffi.Int32 Function(ffi.Pointer<ffi.Void>),
        int Function(ffi.Pointer<ffi.Void>)>('lyric_get_error_code');
    _playLibrary = _lib.lookupFunction<ffi.Int32 Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>),
        int Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>)>('lyric_play_library');
    _shuffleAll = _lib.lookupFunction<ffi.Int32 Function(ffi.Pointer<ffi.Void>),
        int Function(ffi.Pointer<ffi.Void>)>('lyric_shuffle_all');
    _setShuffle = _lib.lookupFunction<ffi.Void Function(ffi.Pointer<ffi.Void>, ffi.Int32),
        void Function(ffi.Pointer<ffi.Void>, int)>('lyric_set_shuffle');
    _getShuffle = _lib.lookupFunction<ffi.Int32 Function(ffi.Pointer<ffi.Void>),
        int Function(ffi.Pointer<ffi.Void>)>('lyric_get_shuffle');
    _setRepeat = _lib.lookupFunction<ffi.Void Function(ffi.Pointer<ffi.Void>, ffi.Int32),
        void Function(ffi.Pointer<ffi.Void>, int)>('lyric_set_repeat');
    _getRepeat = _lib.lookupFunction<ffi.Int32 Function(ffi.Pointer<ffi.Void>),
        int Function(ffi.Pointer<ffi.Void>)>('lyric_get_repeat');
    _libCall = _lib.lookupFunction<ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>),
        ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>)>('lyric_lib_call');
    _queueCall = _lib.lookupFunction<ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>),
        ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>)>('lyric_queue_call');
    _soundCall = _lib.lookupFunction<ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>),
        ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>)>('lyric_sound_call');
    _sleepCall = _lib.lookupFunction<ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>),
        ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>)>('lyric_sleep_call');
    _lyricsJson = _lib.lookupFunction<ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>),
        ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>)>('lyric_lyrics_json');
    _backupCall = _lib.lookupFunction<ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>),
        ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>)>('lyric_backup_call');
    _setPrivate = _lib.lookupFunction<ffi.Void Function(ffi.Pointer<ffi.Void>, ffi.Int32),
        void Function(ffi.Pointer<ffi.Void>, int)>('lyric_set_private_session');
    _getPrivate = _lib.lookupFunction<ffi.Int32 Function(ffi.Pointer<ffi.Void>),
        int Function(ffi.Pointer<ffi.Void>)>('lyric_get_private_session');
    _playContext = _lib.lookupFunction<ffi.Int32 Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>),
        int Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>)>('lyric_play_context');
    _next = _lib.lookupFunction<ffi.Int32 Function(ffi.Pointer<ffi.Void>),
        int Function(ffi.Pointer<ffi.Void>)>('lyric_next');
    _previous = _lib.lookupFunction<ffi.Int32 Function(ffi.Pointer<ffi.Void>),
        int Function(ffi.Pointer<ffi.Void>)>('lyric_previous');
    _currentTrackJson = _lib.lookupFunction<ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>),
        ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>)>('lyric_current_track_json');
    _libraryCount = _lib.lookupFunction<ffi.Int32 Function(ffi.Pointer<ffi.Void>),
        int Function(ffi.Pointer<ffi.Void>)>('lyric_library_count');
    _scanProcessed = _lib.lookupFunction<ffi.Int32 Function(ffi.Pointer<ffi.Void>),
        int Function(ffi.Pointer<ffi.Void>)>('lyric_library_scan_processed');
    _scanTotal = _lib.lookupFunction<ffi.Int32 Function(ffi.Pointer<ffi.Void>),
        int Function(ffi.Pointer<ffi.Void>)>('lyric_library_scan_total');
    _scanRunning = _lib.lookupFunction<ffi.Int32 Function(ffi.Pointer<ffi.Void>),
        int Function(ffi.Pointer<ffi.Void>)>('lyric_library_scan_running');
    _scanCancel = _lib.lookupFunction<ffi.Void Function(ffi.Pointer<ffi.Void>),
        void Function(ffi.Pointer<ffi.Void>)>('lyric_library_scan_cancel');
    _pageJson = _lib.lookupFunction<
        ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Int32, ffi.Int32),
        ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, int, int)>('lyric_library_page_json');
    _stringFree = _lib.lookupFunction<ffi.Void Function(ffi.Pointer<Utf8>),
        void Function(ffi.Pointer<Utf8>)>('lyric_string_free');
    _lastError = _lib.lookupFunction<
        ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>),
        ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>)>('lyric_last_error');
  }

  final ffi.DynamicLibrary _lib;
  final ffi.Pointer<ffi.Void> _handle;

  late final int Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>) _playUri;
  late final void Function(ffi.Pointer<ffi.Void>) _pause;
  late final void Function(ffi.Pointer<ffi.Void>) _resume;
  late final void Function(ffi.Pointer<ffi.Void>) _stop;
  late final int Function(ffi.Pointer<ffi.Void>, int) _seekMs;
  late final int Function(ffi.Pointer<ffi.Void>) _getState;
  late final int Function(ffi.Pointer<ffi.Void>) _getPositionMs;
  late final int Function(ffi.Pointer<ffi.Void>) _getDurationMs;
  late final int Function(ffi.Pointer<ffi.Void>) _getStarvations;
  late final int Function(ffi.Pointer<ffi.Void>) _getErrorCode;
  late final int Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>) _playLibrary;
  late final int Function(ffi.Pointer<ffi.Void>) _shuffleAll;
  late final void Function(ffi.Pointer<ffi.Void>, int) _setShuffle;
  late final int Function(ffi.Pointer<ffi.Void>) _getShuffle;
  late final void Function(ffi.Pointer<ffi.Void>, int) _setRepeat;
  late final int Function(ffi.Pointer<ffi.Void>) _getRepeat;
  late final ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>) _libCall;
  late final ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>) _queueCall;
  late final ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>) _soundCall;
  late final ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>) _sleepCall;
  late final ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>) _lyricsJson;
  late final ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>) _backupCall;
  late final void Function(ffi.Pointer<ffi.Void>, int) _setPrivate;
  late final int Function(ffi.Pointer<ffi.Void>) _getPrivate;
  late final int Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>) _playContext;
  late final int Function(ffi.Pointer<ffi.Void>) _next;
  late final int Function(ffi.Pointer<ffi.Void>) _previous;
  late final ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>) _currentTrackJson;
  late final int Function(ffi.Pointer<ffi.Void>) _libraryCount;
  late final int Function(ffi.Pointer<ffi.Void>) _scanProcessed;
  late final int Function(ffi.Pointer<ffi.Void>) _scanTotal;
  late final int Function(ffi.Pointer<ffi.Void>) _scanRunning;
  late final void Function(ffi.Pointer<ffi.Void>) _scanCancel;
  late final ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, int, int) _pageJson;
  late final void Function(ffi.Pointer<Utf8>) _stringFree;
  late final ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>) _lastError;

  // Values of lyric_get_state in lyric_c.h
  static const stateIdle = 0;
  static const statePlaying = 1;
  static const statePaused = 2;
  static const stateFinished = 3;
  static const stateError = 4;

  // Error codes in lyric_c.h
  static const errOpen = 5; // file missing or unreadable (returned by play at once)
  static const errDecode = 6; // file opened but would not decode (state becomes stateError)

  /// Attaches to the engine the Android service owns. [address] comes from the
  /// platform channel ("engine"). Throws if the library or ABI is wrong.
  static LyricEngine attach(int address) {
    if (address == 0) {
      throw StateError('No engine address');
    }
    final lib = ffi.DynamicLibrary.open('liblyric_engine.so');
    final abi = lib.lookupFunction<ffi.Int32 Function(), int Function()>('lyric_abi_version')();
    if (abi != 1) {
      throw StateError('Unsupported engine ABI version $abi');
    }
    return LyricEngine._(lib, ffi.Pointer<ffi.Void>.fromAddress(address));
  }

  /// Returns 0 on success, otherwise an error code (see [lastError]).
  int play(String path) {
    final c = path.toNativeUtf8();
    try {
      return _playUri(_handle, c);
    } finally {
      malloc.free(c);
    }
  }

  @override
  void pause() => _pause(_handle);
  @override
  void resume() => _resume(_handle);
  void stop() => _stop(_handle);
  @override
  int seekMs(int positionMs) => _seekMs(_handle, positionMs);

  /// 0 idle, 1 playing, 2 paused, 3 finished, 4 error (the last song never played).
  @override
  int get state => _getState(_handle);
  @override
  int get positionMs => _getPositionMs(_handle);
  @override
  int get durationMs => _getDurationMs(_handle);
  int get starvations => _getStarvations(_handle);
  /// 0 when there is no error; see [errOpen] and [errDecode].
  int get errorCode => _getErrorCode(_handle);
  @override
  String get lastError => _lastError(_handle).toDartString();

  // ---- Queue ----

  /// Plays the library from the song with this path; the songs after it follow gaplessly, in library order or,
  /// when shuffle is on, as a random draw that never repeats a song until all have played.
  /// Returns 0 or an error code (5: the file cannot be opened, the current song keeps playing).
  int playLibrary(String startPath) {
    final path = startPath.toNativeUtf8();
    try {
      return _playLibrary(_handle, path);
    } finally {
      malloc.free(path);
    }
  }

  /// Turns shuffle on (and keeps it on) and starts a random song of the library.
  int shuffleAll() => _shuffleAll(_handle);

  /// Shuffle on or off. The audible song keeps playing; only what waits behind it changes.
  @override
  bool get shuffle => _getShuffle(_handle) != 0;
  @override
  set shuffle(bool on) => _setShuffle(_handle, on ? 1 : 0);

  /// Repeat: 0 off, 1 all, 2 one.
  @override
  int get repeat => _getRepeat(_handle);
  @override
  set repeat(int mode) => _setRepeat(_handle, mode);

  /// Ends the current song and starts the next one.
  @override
  int next() => _next(_handle);

  /// After 3 s into a song (or with nothing behind it): restarts it. Otherwise: the song that played before.
  @override
  int previous() => _previous(_handle);

  /// The audible song: `{path, id, title, artist, album, durationMs, hasNext, hasPrevious, shuffle, repeat}`, or `{}`.
  @override
  Map<String, Object?> currentTrack() {
    final text = _currentTrackJson(_handle);
    if (text == ffi.nullptr) return const {};
    try {
      return jsonDecode(text.toDartString()) as Map<String, Object?>;
    } finally {
      _stringFree(text);
    }
  }

  // ---- Lists, library and queue as JSON ----

  /// Plays a list (library, album, artist, playlist, liked or an explicit list of paths). Returns 0 or an error code.
  @override
  int playContext(Map<String, Object?> request) {
    final c = jsonEncode(request).toNativeUtf8();
    try {
      return _playContext(_handle, c);
    } finally {
      malloc.free(c);
    }
  }

  Map<String, Object?> _jsonCall(
          ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>) fn, Map<String, Object?> request) =>
      _textCall(fn, jsonEncode(request));

  Map<String, Object?> _textCall(
      ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>, ffi.Pointer<Utf8>) fn, String argument) {
    final c = argument.toNativeUtf8();
    try {
      final text = fn(_handle, c);
      if (text == ffi.nullptr) return {'ok': false, 'error': 'The engine did not answer'};
      try {
        return (jsonDecode(text.toDartString()) as Map).cast<String, Object?>();
      } finally {
        _stringFree(text);
      }
    } finally {
      malloc.free(c);
    }
  }

  /// One library request (see library_rpc.hpp); the answer always has `ok`.
  @override
  Map<String, Object?> libCall(Map<String, Object?> request) => _jsonCall(_libCall, request);

  /// One queue request (see lyric_queue_call).
  @override
  Map<String, Object?> queueCall(Map<String, Object?> request) => _jsonCall(_queueCall, request);

  @override
  Map<String, Object?> backupCall(Map<String, Object?> request) => _jsonCall(_backupCall, request);

  @override
  bool get privateSession => _getPrivate(_handle) != 0;

  @override
  set privateSession(bool on) => _setPrivate(_handle, on ? 1 : 0);

  @override
  Map<String, Object?> soundCall(Map<String, Object?> request) => _jsonCall(_soundCall, request);

  @override
  Map<String, Object?> sleepCall(Map<String, Object?> request) => _jsonCall(_sleepCall, request);

  @override
  Map<String, Object?> lyricsFor(String path) => _textCall(_lyricsJson, path);

  // ---- Library (the core's song database) ----

  /// Songs in the library database, or -1 if it is not open.
  @override
  int get libraryCount => _libraryCount(_handle);

  /// Progress of the running (or last) scan: entries handled, entries listed, and whether it is running.
  @override
  int get scanProcessed => _scanProcessed(_handle);
  @override
  int get scanTotal => _scanTotal(_handle);
  @override
  bool get scanRunning => _scanRunning(_handle) != 0;
  void cancelScan() => _scanCancel(_handle);

  /// One page of songs, ordered by artist, album, track number, title. Returns `{total, offset, tracks}`.
  Map<String, Object?> libraryPage(int offset, int limit) {
    final text = _pageJson(_handle, offset, limit);
    if (text == ffi.nullptr) {
      return {'total': 0, 'offset': offset, 'tracks': <Object?>[]};
    }
    try {
      return jsonDecode(text.toDartString()) as Map<String, Object?>;
    } finally {
      _stringFree(text);
    }
  }
}
