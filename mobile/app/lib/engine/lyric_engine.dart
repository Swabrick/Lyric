import 'dart:ffi' as ffi;

import 'package:ffi/ffi.dart';

/// Thin Dart wrapper over the C interface in lyric_c.h (mobile/core/include).
/// The engine itself is created natively and shared with the playback service,
/// so this class only attaches to it. Hand-written for now; the TRD generates this
/// with ffigen later.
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
    _getErrorCode = _lib.lookupFunction<ffi.Int32 Function(ffi.Pointer<ffi.Void>),
        int Function(ffi.Pointer<ffi.Void>)>('lyric_get_error_code');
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

  void pause() => _pause(_handle);
  void resume() => _resume(_handle);
  void stop() => _stop(_handle);
  int seekMs(int positionMs) => _seekMs(_handle, positionMs);

  /// 0 idle, 1 playing, 2 paused, 3 finished, 4 error (the last song never played).
  int get state => _getState(_handle);
  int get positionMs => _getPositionMs(_handle);
  int get durationMs => _getDurationMs(_handle);
  int get starvations => _getStarvations(_handle);
  /// 0 when there is no error; see [errOpen] and [errDecode].
  int get errorCode => _getErrorCode(_handle);
  String get lastError => _lastError(_handle).toDartString();
}
