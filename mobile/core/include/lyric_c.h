// Lyric engine C interface (TRD section 7). Flat functions and an opaque handle,
// so Dart FFI, Kotlin (JNI) and Swift can all call it. No exceptions cross it.
#ifndef LYRIC_C_H
#define LYRIC_C_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#define LYRIC_API __attribute__((visibility("default")))
#else
#define LYRIC_API
#endif

#define LYRIC_ABI_VERSION 1

typedef struct lyric_engine lyric_engine;

/* Return codes: 0 is success. Codes 1 to 4 are unchanged from the first version. */
enum {
    LYRIC_OK = 0,
    LYRIC_ERR_ARGUMENT = 1,
    LYRIC_ERR_PREPARE = 2,
    LYRIC_ERR_START = 3,
    LYRIC_ERR_INTERNAL = 4,
    /* The file is missing, is not a regular file or cannot be read.
       Returned by lyric_play_uri at once. */
    LYRIC_ERR_OPEN = 5,
    /* The file exists but cannot be decoded (damaged, empty or an unsupported format).
       lyric_play_uri and lyric_play_library test-decode the file first and return this at once, so the
       current song keeps playing. If decoding fails only later, it is reported through LYRIC_STATE_ERROR. */
    LYRIC_ERR_DECODE = 6,
    /* A library scan is already running. */
    LYRIC_ERR_BUSY = 7
};

/* States returned by lyric_get_state. */
enum {
    LYRIC_STATE_IDLE = 0,
    LYRIC_STATE_PLAYING = 1,
    LYRIC_STATE_PAUSED = 2,
    LYRIC_STATE_FINISHED = 3,
    /* The last lyric_play_uri request never became audible (see LYRIC_ERR_DECODE).
       Stays until the next lyric_play_uri or lyric_stop. */
    LYRIC_STATE_ERROR = 4
};

LYRIC_API int32_t lyric_abi_version(void);

/* Creates an engine, or returns NULL on failure. Free it with lyric_destroy. */
LYRIC_API lyric_engine* lyric_create(void);
LYRIC_API void lyric_destroy(lyric_engine* engine);

/* Plays the file now (starts the engine if needed). path is UTF-8.
   Returns LYRIC_OK when the request was accepted. That does NOT mean the file
   could be decoded to the end: poll lyric_get_state for LYRIC_STATE_ERROR. A missing or
   unreadable file is refused at once with LYRIC_ERR_OPEN, and a file that does not decode with
   LYRIC_ERR_DECODE; either way the current song, if any, keeps playing. Replaces the whole queue:
   it plays a context of one song. */
LYRIC_API int32_t lyric_play_uri(lyric_engine* engine, const char* path_utf8);
LYRIC_API void lyric_pause(lyric_engine* engine);
LYRIC_API void lyric_resume(lyric_engine* engine);
LYRIC_API void lyric_stop(lyric_engine* engine);
LYRIC_API int32_t lyric_seek_ms(lyric_engine* engine, int64_t position_ms);
LYRIC_API void lyric_set_volume(lyric_engine* engine, float volume); /* 0.0 to 1.0 */

LYRIC_API int32_t lyric_get_state(lyric_engine* engine);
LYRIC_API int64_t lyric_get_position_ms(lyric_engine* engine);
LYRIC_API int64_t lyric_get_duration_ms(lyric_engine* engine);
LYRIC_API uint64_t lyric_get_starvations(lyric_engine* engine);

/* The error of the last lyric_play_uri request: 0, LYRIC_ERR_OPEN or LYRIC_ERR_DECODE
   (or one of the older codes). Cleared by the next lyric_play_uri or lyric_stop. */
LYRIC_API int32_t lyric_get_error_code(lyric_engine* engine);

/* Text of the last error for this engine, empty if none. The pointer stays valid
   until the next call to this function on the same thread. */
LYRIC_API const char* lyric_last_error(lyric_engine* engine);

/* ---- Queue ---- */

/* Plays the library starting at the song with this path. The shuffle setting decides what follows: in order
   (library order, from that song) or shuffled (that song first, then a random draw that never repeats a song until
   every song has played, also after the app was killed). Up to 16 songs are kept queued ahead and play gaplessly;
   a worker thread inside the engine keeps them topped up, with or without a UI. Needs the library to be open.
   A file that cannot be opened is refused at once with LYRIC_ERR_OPEN and the current song keeps playing.
   lyric_play_uri plays a context of one song. */
LYRIC_API int32_t lyric_play_library(lyric_engine* engine, const char* start_path_utf8);

/* Turns shuffle on (it stays on) and starts a random song of the library. */
LYRIC_API int32_t lyric_shuffle_all(lyric_engine* engine);

/* Opens (or creates) the file that remembers the shuffle across restarts. Call once, early. Until it is called the
   shuffle is only remembered for this run. Has no effect while something is already playing. */
LYRIC_API int32_t lyric_queue_open(lyric_engine* engine, const char* shuffle_db_path_utf8);

/* Shuffle on or off. The song that is audible keeps playing; only what waits behind it changes. */
LYRIC_API void lyric_set_shuffle(lyric_engine* engine, int32_t on);
LYRIC_API int32_t lyric_get_shuffle(lyric_engine* engine);

/* Repeat: 0 off, 1 all, 2 one. */
LYRIC_API void lyric_set_repeat(lyric_engine* engine, int32_t mode);
LYRIC_API int32_t lyric_get_repeat(lyric_engine* engine);

/* Ends the current song and starts the next one in the queue. LYRIC_ERR_START if nothing is playing. */
LYRIC_API int32_t lyric_next(lyric_engine* engine);

/* More than 3 s into a song, or when no song played before it: restarts the song. Otherwise plays the song that
   played before (after the queue has ended: plays the last song again). */
LYRIC_API int32_t lyric_previous(lyric_engine* engine);

/* The song that is audible now as JSON text: {"path","id","title","artist","album","durationMs","hasNext",
   "hasPrevious","shuffle","repeat","liked","context"}, or "{}" when nothing is playing. Tags come from the library; a song that is
   not in it gets its file name as the title. hasNext: something waits after this song; hasPrevious: a song played
   before it. shuffle is true or false; repeat is 0, 1 or 2. NULL on error.
   Free the result with lyric_string_free. */
LYRIC_API char* lyric_current_track_json(lyric_engine* engine);

/* ---- Library (the core's SQLite database of songs) ---- */

/* Opens (or creates) the library database file. Call once, before any other library call, from the thread
   that created the engine. Calling it again returns LYRIC_OK. */
LYRIC_API int32_t lyric_library_open(lyric_engine* engine, const char* db_path_utf8);

/* Number of songs in the library, or -1 if the library is not open. */
LYRIC_API int32_t lyric_library_count(lyric_engine* engine);

typedef struct lyric_scan_result {
    int32_t added;
    int32_t updated;
    int32_t unchanged;
    int32_t failed;    /* listed but not readable as media */
    int32_t missing;   /* in the library but not in this listing; NOTHING is deleted */
    int32_t cancelled; /* 1 if stopped early */
} lyric_scan_result;

/* Brings the library up to date from a listing of files: paths[i] (UTF-8), sizes[i], mtimes[i]. New files are
   added, changed ones re-read, unchanged ones skipped. Blocks until done: call from a worker thread. Returns
   LYRIC_ERR_BUSY if a scan is already running. */
LYRIC_API int32_t lyric_library_scan(lyric_engine* engine, const char* const* paths, const int64_t* sizes,
                                     const int64_t* mtimes, int32_t count, lyric_scan_result* out);
LYRIC_API void lyric_library_scan_cancel(lyric_engine* engine);
/* Progress of the running (or last) scan; safe to call from any thread. */
LYRIC_API int32_t lyric_library_scan_processed(lyric_engine* engine);
LYRIC_API int32_t lyric_library_scan_total(lyric_engine* engine);
LYRIC_API int32_t lyric_library_scan_running(lyric_engine* engine); /* 1 while a scan runs */

/* A page of songs as JSON text: {"total":N,"offset":O,"tracks":[{id,path,title,artist,album,albumArtist,genre,
   year,trackNumber,durationMs,playCount,liked},...]}. Ordered by artist, album, track number, title.
   NULL on error. Free the result with lyric_string_free. */
LYRIC_API char* lyric_library_page_json(lyric_engine* engine, int32_t offset, int32_t limit);
LYRIC_API void lyric_string_free(char* text);

/* ---- The library and the queue as JSON (the app's UI talks to the core through these) ---- */

/* One request, one answer: the library's lists, search, likes and playlists. See library_rpc.hpp for the
   operations. Answers are {"ok":true,...} or {"ok":false,"error":"..."}; NULL only on an internal failure.
   Free the result with lyric_string_free. */
LYRIC_API char* lyric_lib_call(lyric_engine* engine, const char* request_json_utf8);

/* Plays a list: {"kind":"library"|"album"|"artist"|"playlist"|"liked"|"paths", "album","artist","id","paths":[..],
   "start":"<path>" (optional), "shuffle":-1|0|1, "sort":"title"} (sort applies to kind library: A to Z by title instead of library order).
   shuffle -1 keeps the setting; 0 and 1 set it (in order, shuffled).
   A start song that cannot be opened is refused at once and the current song keeps playing. */
LYRIC_API int32_t lyric_play_context(lyric_engine* engine, const char* request_json_utf8);

/* The waiting queue: {"op":"play_next","path"} {"op":"add","path"} {"op":"remove","index"} {"op":"jump","index"}
   {"op":"list"} (the songs that will play next, with their tags). index counts from the song after the audible one.
   Free the result with lyric_string_free. */
LYRIC_API char* lyric_queue_call(lyric_engine* engine, const char* request_json_utf8);

/* Private session: while on, what plays is not learned from (no play counts, nothing in "recently played"). */
LYRIC_API void lyric_set_private_session(lyric_engine* engine, int32_t on);
LYRIC_API int32_t lyric_get_private_session(lyric_engine* engine);

/* Backup and restore of the library and sound settings, see backup.hpp:
   {"op":"create","path","extras":{"sound.json":"<text>"}} | {"op":"inspect","path"} | {"op":"restore","path"}.
   A damaged file is refused before anything changes. Free the result with lyric_string_free. */
LYRIC_API char* lyric_backup_call(lyric_engine* engine, const char* request_json_utf8);

/* The sound controls: {"op":"apply","eq":[10 dB values],"loudness":"off|balanced|strong|night","crossfeed":0..3,
   "crossfadeSeconds":0..12,"mono":bool,"gapless":bool}. Every field is optional; values are clamped; a bad request
   changes nothing. Answer: {"ok":true} or {"ok":false,"error":"..."}. Free the result with lyric_string_free. */
LYRIC_API char* lyric_sound_call(lyric_engine* engine, const char* request_json_utf8);

/* The sleep timer, which lives in the engine and so keeps working when the app is closed:
   {"op":"set","seconds":N} | {"op":"end_of_song"} | {"op":"cancel"} | {"op":"extend","seconds":N} | {"op":"get"}.
   The sound fades out over the last 20 s, then playback pauses. Answer: {"ok":true,"active":bool,"endOfSong":bool,
   "remainingSeconds":N}. Free the result with lyric_string_free. */
LYRIC_API char* lyric_sleep_call(lyric_engine* engine, const char* request_json_utf8);

/* Picks up where the last run left off, with no app running: reads the state file the app keeps ("playback.json")
   and the sound file ("sound.json"), applies the sound, and starts the remembered list at the remembered song and
   position. Used by the playback service when a lock-screen or Bluetooth button is pressed after the app was closed.
   Returns 0 or an error code. Needs the library and queue to be open first. */
LYRIC_API int32_t lyric_resume_saved(lyric_engine* engine, const char* state_file_utf8, const char* sound_file_utf8);

/* The lyrics of a song as JSON: {"ok":true,"found":bool,"synced":bool,"source":"tags"|"file"|"none",
   "lines":[{"t":ms or -1,"text":"..."}]}. Looks for a .lrc beside the song, then at the lyrics in the file's tags.
   Free the result with lyric_string_free. */
LYRIC_API char* lyric_lyrics_json(lyric_engine* engine, const char* path_utf8);

#ifdef __cplusplus
}
#endif

#endif /* LYRIC_C_H */
