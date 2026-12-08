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

    /** The files the app keeps its last playback and sound settings in (set when the service starts). */
    @Volatile
    var stateFile: String = ""

    @Volatile
    var soundFile: String = ""

    /** Set by the playback service while it runs. */
    @Volatile
    var focus: AudioFocusController? = null

    /**
     * Makes the engine usable with no app screen: creates it and opens the library and the shuffle memory. Safe to
     * call again (the app screen does the same when it starts).
     */
    @Synchronized
    fun prepare(filesDir: java.io.File): Long {
        val h = getOrCreate()
        NativeEngine.libraryOpen(h, java.io.File(filesDir, "library.db").absolutePath.toByteArray(Charsets.UTF_8))
        NativeEngine.queueOpen(h, java.io.File(filesDir, "shuffle.db").absolutePath.toByteArray(Charsets.UTF_8))
        stateFile = java.io.File(filesDir, "playback.json").absolutePath
        soundFile = java.io.File(filesDir, "sound.json").absolutePath
        return h
    }

    @Synchronized
    fun getOrCreate(): Long {
        if (handle == 0L) {
            handle = NativeEngine.create()
        }
        return handle
    }
}
