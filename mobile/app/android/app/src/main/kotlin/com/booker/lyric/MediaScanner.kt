package com.booker.lyric

import android.content.Context
import android.provider.MediaStore
import android.util.Log

/**
 * Lists the music the phone's media index knows about (TRD 5.3: the platform enumerates, the core
 * processes). This first version returns plain rows to Dart for a test screen; the real library
 * will feed the core's scanner instead.
 */
object MediaScanner {
    private const val TAG = "LyricScan"

    @Suppress("DEPRECATION") // DATA is the only column that gives the engine a plain file path
    fun scan(context: Context): List<Map<String, Any?>> {
        val started = System.currentTimeMillis()
        val media = MediaStore.Audio.Media.EXTERNAL_CONTENT_URI
        val projection = arrayOf(
            MediaStore.Audio.Media._ID,
            MediaStore.Audio.Media.TITLE,
            MediaStore.Audio.Media.ARTIST,
            MediaStore.Audio.Media.ALBUM,
            MediaStore.Audio.Media.DURATION,
            MediaStore.Audio.Media.DATA,
            MediaStore.Audio.Media.SIZE,
            MediaStore.Audio.Media.DATE_MODIFIED
        )
        // IS_MUSIC leaves out ringtones, alarms, notification sounds and call recordings.
        val selection = "${MediaStore.Audio.Media.IS_MUSIC} != 0"
        val order = "${MediaStore.Audio.Media.TITLE} COLLATE NOCASE ASC"

        val songs = ArrayList<Map<String, Any?>>()
        context.contentResolver.query(media, projection, selection, null, order)?.use { c ->
            val id = c.getColumnIndexOrThrow(MediaStore.Audio.Media._ID)
            val title = c.getColumnIndexOrThrow(MediaStore.Audio.Media.TITLE)
            val artist = c.getColumnIndexOrThrow(MediaStore.Audio.Media.ARTIST)
            val album = c.getColumnIndexOrThrow(MediaStore.Audio.Media.ALBUM)
            val duration = c.getColumnIndexOrThrow(MediaStore.Audio.Media.DURATION)
            val data = c.getColumnIndexOrThrow(MediaStore.Audio.Media.DATA)
            val size = c.getColumnIndexOrThrow(MediaStore.Audio.Media.SIZE)
            val modified = c.getColumnIndexOrThrow(MediaStore.Audio.Media.DATE_MODIFIED)
            while (c.moveToNext()) {
                val path = c.getString(data) ?: continue // a row with no path cannot be played by the engine
                songs.add(
                    mapOf(
                        "id" to c.getLong(id),
                        "title" to c.getString(title),
                        "artist" to c.getString(artist),
                        "album" to c.getString(album),
                        "durationMs" to c.getLong(duration),
                        "path" to path,
                        "sizeBytes" to c.getLong(size),
                        "modifiedSeconds" to c.getLong(modified)
                    )
                )
            }
        }
        Log.i(TAG, "scan: ${songs.size} songs in ${System.currentTimeMillis() - started} ms")
        return songs
    }
}
