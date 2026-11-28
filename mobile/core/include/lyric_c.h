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

/* Return codes: 0 is success. */
enum {
    LYRIC_OK = 0,
    LYRIC_ERR_ARGUMENT = 1,
    LYRIC_ERR_PREPARE = 2,
    LYRIC_ERR_START = 3,
    LYRIC_ERR_INTERNAL = 4
};

/* States returned by lyric_get_state. */
enum {
    LYRIC_STATE_IDLE = 0,
    LYRIC_STATE_PLAYING = 1,
    LYRIC_STATE_PAUSED = 2,
    LYRIC_STATE_FINISHED = 3
};

LYRIC_API int32_t lyric_abi_version(void);

/* Creates an engine, or returns NULL on failure. Free it with lyric_destroy. */
LYRIC_API lyric_engine* lyric_create(void);
LYRIC_API void lyric_destroy(lyric_engine* engine);

/* Plays the file now (starts the engine if needed). path is UTF-8. */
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

/* Text of the last error for this engine; valid until the next call. */
LYRIC_API const char* lyric_last_error(lyric_engine* engine);

#ifdef __cplusplus
}
#endif

#endif /* LYRIC_C_H */
