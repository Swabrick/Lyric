// JNI bridge: lets the Kotlin playback service call the engine in lyric_c.h.
// Kotlin side: com.booker.lyric.NativeEngine
#include <jni.h>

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

JNIEXPORT jint JNICALL Java_com_booker_lyric_NativeEngine_play(JNIEnv* env, jobject, jlong handle,
                                                               jstring path) {
    if (path == nullptr) {
        return LYRIC_ERR_ARGUMENT;
    }
    const char* utf = env->GetStringUTFChars(path, nullptr);
    if (utf == nullptr) {
        return LYRIC_ERR_INTERNAL;
    }
    const int32_t code = lyric_play_uri(eng(handle), utf);
    env->ReleaseStringUTFChars(path, utf);
    return code;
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

}  // extern "C"
