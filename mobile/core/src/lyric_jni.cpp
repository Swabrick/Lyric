// JNI bridge: lets the Kotlin playback service call the engine in lyric_c.h.
// Kotlin side: com.booker.lyric.NativeEngine
#include <jni.h>

#include <cstdint>
#include <cstring>
#include <vector>

#include "lyric_c.h"

namespace {
lyric_engine* eng(jlong handle) {
    return reinterpret_cast<lyric_engine*>(handle);
}
}  // namespace

extern "C" {

JNIEXPORT jlong JNICALL Java_com_booker_lyric_NativeEngine_create(JNIEnv*, jobject) {
    return reinterpret_cast<jlong>(lyric_create());
}

JNIEXPORT void JNICALL Java_com_booker_lyric_NativeEngine_pause(JNIEnv*, jobject, jlong handle) {
    lyric_pause(eng(handle));
}

JNIEXPORT void JNICALL Java_com_booker_lyric_NativeEngine_resume(JNIEnv*, jobject, jlong handle) {
    lyric_resume(eng(handle));
}

JNIEXPORT void JNICALL Java_com_booker_lyric_NativeEngine_stop(JNIEnv*, jobject, jlong handle) {
    lyric_stop(eng(handle));
}

JNIEXPORT jint JNICALL Java_com_booker_lyric_NativeEngine_seekMs(JNIEnv*, jobject, jlong handle,
                                                                 jlong positionMs) {
    return lyric_seek_ms(eng(handle), positionMs);
}

JNIEXPORT jint JNICALL Java_com_booker_lyric_NativeEngine_state(JNIEnv*, jobject, jlong handle) {
    return lyric_get_state(eng(handle));
}

JNIEXPORT jlong JNICALL Java_com_booker_lyric_NativeEngine_positionMs(JNIEnv*, jobject,
                                                                      jlong handle) {
    return lyric_get_position_ms(eng(handle));
}

JNIEXPORT jlong JNICALL Java_com_booker_lyric_NativeEngine_durationMs(JNIEnv*, jobject,
                                                                      jlong handle) {
    return lyric_get_duration_ms(eng(handle));
}

JNIEXPORT void JNICALL Java_com_booker_lyric_NativeEngine_setVolume(JNIEnv*, jobject, jlong handle,
                                                                  jfloat volume) {
    lyric_set_volume(eng(handle), volume);
}

JNIEXPORT jint JNICALL Java_com_booker_lyric_NativeEngine_errorCode(JNIEnv*, jobject, jlong handle) {
    return lyric_get_error_code(eng(handle));
}

JNIEXPORT jstring JNICALL Java_com_booker_lyric_NativeEngine_lastError(JNIEnv* env, jobject,
                                                                       jlong handle) {
    return env->NewStringUTF(lyric_last_error(eng(handle)));
}

JNIEXPORT jint JNICALL Java_com_booker_lyric_NativeEngine_next(JNIEnv*, jobject, jlong handle) {
    return lyric_next(eng(handle));
}

JNIEXPORT jint JNICALL Java_com_booker_lyric_NativeEngine_previous(JNIEnv*, jobject, jlong handle) {
    return lyric_previous(eng(handle));
}

// The audible song as UTF-8 JSON bytes (titles can hold emoji, which jstring cannot carry safely).
JNIEXPORT jbyteArray JNICALL Java_com_booker_lyric_NativeEngine_currentTrack(JNIEnv* env, jobject, jlong handle) {
    char* text = lyric_current_track_json(eng(handle));
    const char* data = text != nullptr ? text : "{}";
    const jsize length = static_cast<jsize>(std::strlen(data));
    jbyteArray out = env->NewByteArray(length);
    if (out != nullptr) {
        env->SetByteArrayRegion(out, 0, length, reinterpret_cast<const jbyte*>(data));
    }
    lyric_string_free(text);
    return out;
}

// Paths cross JNI as UTF-8 byte arrays, never as jstring: GetStringUTFChars gives "modified UTF-8", which writes
// an emoji (common in file names) as two 3-byte halves, so the path would not match the real file.
JNIEXPORT jint JNICALL Java_com_booker_lyric_NativeEngine_libraryOpen(JNIEnv* env, jobject, jlong handle,
                                                                      jbyteArray dbPath) {
    if (dbPath == nullptr) {
        return LYRIC_ERR_ARGUMENT;
    }
    const jsize length = env->GetArrayLength(dbPath);
    std::vector<char> text(static_cast<std::size_t>(length) + 1, '\0');
    env->GetByteArrayRegion(dbPath, 0, length, reinterpret_cast<jbyte*>(text.data()));
    return lyric_library_open(eng(handle), text.data());
}

JNIEXPORT jint JNICALL Java_com_booker_lyric_NativeEngine_queueOpen(JNIEnv* env, jobject, jlong handle,
                                                                    jbyteArray dbPath) {
    if (dbPath == nullptr) {
        return LYRIC_ERR_ARGUMENT;
    }
    const jsize length = env->GetArrayLength(dbPath);
    std::vector<char> text(static_cast<std::size_t>(length) + 1, '\0');
    env->GetByteArrayRegion(dbPath, 0, length, reinterpret_cast<jbyte*>(text.data()));
    return lyric_queue_open(eng(handle), text.data());
}

JNIEXPORT jint JNICALL Java_com_booker_lyric_NativeEngine_resumeSaved(JNIEnv* env, jobject, jlong handle,
                                                                      jbyteArray stateFile, jbyteArray soundFile) {
    if (stateFile == nullptr) {
        return LYRIC_ERR_ARGUMENT;
    }
    auto text = [env](jbyteArray bytes) {
        const jsize length = env->GetArrayLength(bytes);
        std::vector<char> out(static_cast<std::size_t>(length) + 1, '\0');
        env->GetByteArrayRegion(bytes, 0, length, reinterpret_cast<jbyte*>(out.data()));
        return out;
    };
    const std::vector<char> state = text(stateFile);
    const std::vector<char> sound = soundFile != nullptr ? text(soundFile) : std::vector<char>{'\0'};
    return lyric_resume_saved(eng(handle), state.data(), sound.data());
}

// paths: every path in UTF-8, each followed by one zero byte. Returns
// [code, added, updated, unchanged, failed, missing, cancelled].
JNIEXPORT jintArray JNICALL Java_com_booker_lyric_NativeEngine_libraryScan(JNIEnv* env, jobject, jlong handle,
                                                                           jbyteArray packedPaths, jlongArray sizes,
                                                                           jlongArray mtimes) {
    jint result[7] = {LYRIC_ERR_ARGUMENT, 0, 0, 0, 0, 0, 0};
    const jsize count = (sizes != nullptr) ? env->GetArrayLength(sizes) : 0;
    if (packedPaths != nullptr && sizes != nullptr && mtimes != nullptr && env->GetArrayLength(mtimes) == count) {
        const jsize bytes = env->GetArrayLength(packedPaths);
        std::vector<char> text(static_cast<std::size_t>(bytes) + 1, '\0');
        env->GetByteArrayRegion(packedPaths, 0, bytes, reinterpret_cast<jbyte*>(text.data()));
        std::vector<jlong> sizeValues(static_cast<std::size_t>(count));
        std::vector<jlong> timeValues(static_cast<std::size_t>(count));
        if (count > 0) {
            env->GetLongArrayRegion(sizes, 0, count, sizeValues.data());
            env->GetLongArrayRegion(mtimes, 0, count, timeValues.data());
        }

        std::vector<const char*> pointers;
        std::vector<int64_t> sizeList(sizeValues.begin(), sizeValues.end());
        std::vector<int64_t> timeList(timeValues.begin(), timeValues.end());
        std::size_t position = 0;
        bool consistent = true;
        for (jsize i = 0; i < count; ++i) {
            if (position >= static_cast<std::size_t>(bytes)) {
                consistent = false;  // fewer paths than sizes
                break;
            }
            pointers.push_back(text.data() + position);
            position += std::strlen(text.data() + position) + 1;
        }
        if (consistent) {
            lyric_scan_result r{};
            result[0] = lyric_library_scan(eng(handle), pointers.data(), sizeList.data(), timeList.data(), count, &r);
            result[1] = r.added;
            result[2] = r.updated;
            result[3] = r.unchanged;
            result[4] = r.failed;
            result[5] = r.missing;
            result[6] = r.cancelled;
        }
    }
    jintArray out = env->NewIntArray(7);
    if (out != nullptr) {
        env->SetIntArrayRegion(out, 0, 7, result);
    }
    return out;
}

}  // extern "C"
