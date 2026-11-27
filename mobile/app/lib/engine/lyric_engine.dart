import 'dart:ffi' as ffi;

import 'package:ffi/ffi.dart';

/// Thin Dart wrapper over the C interface in lyric_c.h (mobile/core/include).
/// Hand-written for the spike; the TRD generates this with ffigen later.
class LyricEngine {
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
  late final ffi.Pointer<Utf8> Function(ffi.Pointer<ffi.Void>) _lastError;

  /// Loads liblyric_engine.so and creates an engine. Throws if it cannot.
  static LyricEngine create() {
    final lib = ffi.DynamicLibrary.open('liblyric_engine.so');
    final abi = lib.lookupFunction<ffi.Int32 Function(), int Function()>('lyric_abi_version')();
    if (abi != 1) {
      throw StateError('Unsupported engine ABI version $abi');
    }
    final handle = lib.lookupFunction<ffi.Pointer<ffi.Void> Function(),
        ffi.Pointer<ffi.Void> Function()>('lyric_create')();
    if (handle == ffi.nullptr) {
      throw StateError('lyric_create failed');
    }
    return LyricEngine._(lib, handle);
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

  void pause() => _pause(_handle);
  void resume() => _resume(_handle);
  void stop() => _stop(_handle);
  int seekMs(int positionMs) => _seekMs(_handle, positionMs);

  /// 0 idle, 1 playing, 2 paused, 3 finished.
  int get state => _getState(_handle);
  int get positionMs => _getPositionMs(_handle);
  int get durationMs => _getDurationMs(_handle);
  int get starvations => _getStarvations(_handle);
  String get lastError => _lastError(_handle).toDartString();

  void dispose() {
    _lib.lookupFunction<ffi.Void Function(ffi.Pointer<ffi.Void>),
        void Function(ffi.Pointer<ffi.Void>)>('lyric_destroy')(_handle);
  }
}
