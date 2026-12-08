/// What the app needs from the native engine. [LyricEngine] implements it over FFI; tests use a fake.
abstract class EngineApi {
  /// 0 idle, 1 playing, 2 paused, 3 finished, 4 error.
  int get state;
  int get positionMs;
  int get durationMs;
  String get lastError;

  /// The audible song: `{path, id, title, artist, album, durationMs, liked, hasNext, hasPrevious, shuffle,
  /// repeat}`, or `{}`.
  Map<String, Object?> currentTrack();

  void pause();
  void resume();
  int seekMs(int positionMs);
  int next();
  int previous();

  bool get shuffle;
  set shuffle(bool on);

  /// 0 off, 1 all, 2 one.
  int get repeat;
  set repeat(int mode);

  /// Plays a list, see lyric_play_context. Returns 0 or an error code.
  int playContext(Map<String, Object?> request);

  /// One library request, see library_rpc.hpp. The answer always has `ok`.
  Map<String, Object?> libCall(Map<String, Object?> request);

  /// One queue request, see lyric_queue_call.
  Map<String, Object?> queueCall(Map<String, Object?> request);

  /// The sound controls, see lyric_sound_call. The answer always has `ok`.
  Map<String, Object?> soundCall(Map<String, Object?> request);

  /// The sleep timer, see lyric_sleep_call.
  Map<String, Object?> sleepCall(Map<String, Object?> request);

  /// Backup and restore, see lyric_backup_call.
  Map<String, Object?> backupCall(Map<String, Object?> request);

  /// While on, nothing is learned from what plays (no play counts, no "recently played").
  bool get privateSession;
  set privateSession(bool on);

  /// The lyrics of a song, see lyric_lyrics_json.
  Map<String, Object?> lyricsFor(String path);

  int get libraryCount;
  int get scanProcessed;
  int get scanTotal;
  bool get scanRunning;
}
