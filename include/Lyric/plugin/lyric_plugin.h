/*
 * lyric_plugin.h - the C ABI for Lyric Media Engine plugins.
 *
 * A plugin is a shared library (.dll on Windows, .so on Linux) that exports
 * ONE function, lyric_plugin_get_descriptor(), returning a description of
 * what it offers. The host loads the library, calls that function, checks
 * the version, and then uses the function pointers inside.
 *
 * Why plain C? C++ has no stable binary interface: a plugin built with a
 * different compiler (or even a different version of the same one) can
 * crash the host if they share std::string, std::vector, exceptions or
 * virtual classes. Plain C structs and function pointers are the same
 * everywhere, so plugins can be built by anyone, with any compiler, in any
 * language that can export C functions.
 *
 * Rules for plugin authors:
 *   - Never let a C++ exception escape from any function in this API.
 *   - Strings are UTF-8, NUL-terminated.
 *   - Fill in every `struct_size` field with sizeof() of YOUR copy of the
 *     struct - it lets the host stay compatible when later versions add
 *     fields at the end.
 *   - audio-filter and visualizer instances are used from one thread at a
 *     time, but not necessarily the same thread for every call.
 *
 * Minimal plugin (see tests/plugin/TestGainPlugin.cpp for a full example):
 *
 *     LYRIC_PLUGIN_EXPORT const LyricPluginDescriptor* lyric_plugin_get_descriptor(void) {
 *         return &my_descriptor;
 *     }
 */

#ifndef LYRIC_PLUGIN_H
#define LYRIC_PLUGIN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bumped only when an existing field changes meaning or is removed. Adding
 * new fields at the end of a struct does NOT change it. */
#define LYRIC_PLUGIN_API_VERSION 1u

/* Name of the one function every plugin must export. */
#define LYRIC_PLUGIN_ENTRY_POINT "lyric_plugin_get_descriptor"

#if defined(_WIN32)
#  define LYRIC_PLUGIN_EXPORT __declspec(dllexport)
#elif defined(__GNUC__)
#  define LYRIC_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#  define LYRIC_PLUGIN_EXPORT
#endif

/* What kind of plugin this is (LyricPluginDescriptor::type). */
#define LYRIC_PLUGIN_TYPE_AUDIO_FILTER      1u
#define LYRIC_PLUGIN_TYPE_VISUALIZER        2u
#define LYRIC_PLUGIN_TYPE_METADATA_SCRAPER  3u

/* ---- Audio filter: processes PCM in place, e.g. an extra EQ or reverb ---- */
typedef struct LyricAudioFilterApi {
    uint32_t struct_size;

    /* Creates one filter instance for a stream. Returns NULL on failure. */
    void* (*create)(int32_t sample_rate, int32_t channel_count);

    /* Processes `frame_count` frames of interleaved float samples in place.
     * Called on the audio pipeline's thread: do not block, allocate, or lock. */
    void (*process)(void* instance, float* interleaved, int32_t frame_count);

    void (*destroy)(void* instance);
} LyricAudioFilterApi;

/* ---- Visualizer: paints a frame from spectrum bars ---- */
typedef struct LyricVisualizerApi {
    uint32_t struct_size;

    void* (*create)(int32_t bar_count);

    /* `bars` holds `bar_count` levels in 0..1. Paint the whole
     * width*height RGBA8 image (4 bytes per pixel, rows tightly packed). */
    void (*render)(void* instance, const float* bars, int32_t bar_count,
                   uint8_t* rgba, int32_t width, int32_t height);

    void (*destroy)(void* instance);
} LyricVisualizerApi;

/* ---- Metadata scraper: looks up info about a file (art, tags, lyrics) ---- */
typedef struct LyricMetadataScraperApi {
    uint32_t struct_size;

    /* Writes a UTF-8 JSON object describing `file_path_utf8` into `out_json`
     * (at most `out_capacity` bytes, including the NUL). Returns the number
     * of bytes needed including the NUL: if that is larger than
     * out_capacity nothing was written and the host retries with a bigger
     * buffer. Returns a negative number on failure. */
    int32_t (*lookup)(const char* file_path_utf8, char* out_json, int32_t out_capacity);
} LyricMetadataScraperApi;

/* ---- The descriptor a plugin returns ---- */
typedef struct LyricPluginDescriptor {
    uint32_t struct_size;   /* sizeof(LyricPluginDescriptor) */
    uint32_t api_version;   /* LYRIC_PLUGIN_API_VERSION */
    uint32_t type;          /* one of LYRIC_PLUGIN_TYPE_* */

    const char* name;       /* e.g. "Warm Tube Saturation" */
    const char* author;
    const char* version;    /* the plugin's own version, free-form */

    /* Fill in exactly the one that matches `type`; leave the others NULL. */
    const LyricAudioFilterApi* audio_filter;
    const LyricVisualizerApi* visualizer;
    const LyricMetadataScraperApi* metadata_scraper;
} LyricPluginDescriptor;

/* Signature of the exported entry point. */
typedef const LyricPluginDescriptor* (*LyricPluginGetDescriptorFn)(void);

#ifdef __cplusplus
}
#endif

#endif /* LYRIC_PLUGIN_H */
