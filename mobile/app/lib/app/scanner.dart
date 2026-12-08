import 'dart:async';

import '../core/engine_api.dart';
import '../core/library_api.dart';
import '../library/device_library.dart';

/// Where the music scan stands, for the screens that show it.
class ScanState {
  const ScanState({
    this.access = AudioAccess.denied,
    this.running = false,
    this.processed = 0,
    this.total = 0,
    this.last,
    this.error,
  });

  final AudioAccess access;
  final bool running;
  final int processed;
  final int total;

  /// What the last finished scan did.
  final ScanSummary? last;
  final String? error;

  double? get progress => total > 0 ? (processed / total).clamp(0.0, 1.0) : null;

  ScanState copyWith({
    AudioAccess? access,
    bool? running,
    int? processed,
    int? total,
    ScanSummary? last,
    String? error,
    bool clearError = false,
  }) =>
      ScanState(
        access: access ?? this.access,
        running: running ?? this.running,
        processed: processed ?? this.processed,
        total: total ?? this.total,
        last: last ?? this.last,
        error: clearError ? null : (error ?? this.error),
      );
}

/// Asks for access to the phone's music and keeps the library up to date. A scan only adds and updates songs; it
/// never deletes one (a song that went missing becomes unavailable, not lost).
class LibraryScanner {
  LibraryScanner(this._engine, this._library);

  final EngineApi _engine;
  final LibraryApi _library;
  final StreamController<ScanState> _controller = StreamController<ScanState>.broadcast();

  ScanState state = const ScanState();
  Timer? _poll;

  Stream<ScanState> get stream => _controller.stream;

  void _emit(ScanState next) {
    state = next;
    if (!_controller.isClosed) _controller.add(next);
  }

  Future<AudioAccess> refreshAccess() async {
    final access = await DeviceLibrary.access();
    _emit(state.copyWith(access: access));
    return access;
  }

  Future<AudioAccess> requestAccess() async {
    final access = await DeviceLibrary.requestAccess();
    _emit(state.copyWith(access: access));
    return access;
  }

  Future<void> openAppSettings() => DeviceLibrary.openAppSettings();

  /// Scans when the app already has access (cheap when nothing changed). Called at start-up.
  Future<void> scanIfAllowed() async {
    final access = await refreshAccess();
    if (access == AudioAccess.granted) await scan();
  }

  /// Reads the phone's music into the library. Does nothing if a scan is already running.
  Future<void> scan() async {
    if (state.running) return;
    _emit(state.copyWith(running: true, processed: 0, total: 0, clearError: true));
    _poll?.cancel();
    _poll = Timer.periodic(const Duration(milliseconds: 300), (_) {
      _emit(state.copyWith(processed: _engine.scanProcessed, total: _engine.scanTotal));
    });
    try {
      final summary = await DeviceLibrary.scanIntoCore();
      _emit(state.copyWith(running: false, last: summary, processed: summary.listed, total: summary.listed));
    } catch (e) {
      _emit(state.copyWith(running: false, error: 'The scan failed: $e'));
    } finally {
      _poll?.cancel();
      _library.announceChange();
    }
  }

  void dispose() {
    _poll?.cancel();
    _controller.close();
  }
}
