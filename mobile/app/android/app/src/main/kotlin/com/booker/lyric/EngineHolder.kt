package com.booker.lyric

/**
 * Owns the one engine for this process. The Flutter screen and the playback service
 * both use this same engine. It lives until the process ends, so neither side can be
 * left holding a dangling pointer if Android stops the service.
 */
object EngineHolder {
    @Volatile
    var handle: Long = 0L
        private set

    @Volatile
    var title: String = "Lyric"

    @Volatile
    var artist: String = ""

    /** Set by the playback service while it runs. */
    @Volatile
    var focus: AudioFocusController? = null

    @Synchronized
    fun getOrCreate(): Long {
        if (handle == 0L) {
            handle = NativeEngine.create()
        }
        return handle
    }
}
