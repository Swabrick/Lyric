package com.booker.lyric

/** JNI bridge to liblyric_engine.so (mobile/core/src/lyric_jni.cpp). */
object NativeEngine {
    init {
        System.loadLibrary("lyric_engine")
    }

    external fun create(): Long
    external fun play(handle: Long, path: String): Int
    external fun pause(handle: Long)
    external fun resume(handle: Long)
    external fun stop(handle: Long)
    external fun setVolume(handle: Long, volume: Float)
    external fun seekMs(handle: Long, positionMs: Long): Int
    external fun state(handle: Long): Int
    external fun positionMs(handle: Long): Long
    external fun durationMs(handle: Long): Long
    external fun errorCode(handle: Long): Int
    external fun lastError(handle: Long): String

    /** Ends the current song and starts the next one in the queue. */
    external fun next(handle: Long): Int

    /** Restarts the song after 3 s, otherwise plays the previous one. */
    external fun previous(handle: Long): Int

    /** The audible song as UTF-8 JSON: path, id, title, artist, album, durationMs, queueIndex, queueCount. */
    external fun currentTrack(handle: Long): ByteArray

    /** Opens the library database. [dbPath] is the file path as UTF-8 bytes. Returns 0 or an error code. */
    external fun libraryOpen(handle: Long, dbPath: ByteArray): Int

    /**
     * Scans a file listing into the library (blocks; call off the main thread). [packedPaths] holds every
     * path as UTF-8 followed by one zero byte. Returns [code, added, updated, unchanged, failed, missing, cancelled].
     */
    external fun libraryScan(handle: Long, packedPaths: ByteArray, sizes: LongArray, mtimes: LongArray): IntArray
}
