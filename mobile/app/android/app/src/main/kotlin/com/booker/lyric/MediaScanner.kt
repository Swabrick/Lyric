package com.booker.lyric

import android.content.Context
import android.provider.MediaStore
import android.util.Log
import java.io.ByteArrayOutputStream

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

    /**
     * Lists the phone's music and hands the listing to the core, which reads the tags itself and stores the
     * songs in the library database. Blocks: call from a background thread.
     * Returns the counts for Dart: code, added, updated, unchanged, failed, missing, cancelled, listed, and
     * the milliseconds spent listing and in the core.
     */
    fun scanIntoLibrary(context: Context, handle: Long): Map<String, Any?> {
        val listingStart = System.currentTimeMillis()
        val songs = scan(context)
        val listingMs = System.currentTimeMillis() - listingStart

        // Paths travel as UTF-8 bytes, each followed by a zero byte (see NativeEngine.libraryScan).
        val packed = ByteArrayOutputStream()
        val sizes = LongArray(songs.size)
        val mtimes = LongArray(songs.size)
        songs.forEachIndexed { i, song ->
            packed.write((song["path"] as String).toByteArray(Charsets.UTF_8))
            packed.write(0)
            sizes[i] = song["sizeBytes"] as Long
            mtimes[i] = song["modifiedSeconds"] as Long
        }

        val coreStart = System.currentTimeMillis()
        val r = NativeEngine.libraryScan(handle, packed.toByteArray(), sizes, mtimes)
        val coreMs = System.currentTimeMillis() - coreStart
        Log.i(TAG, "library scan: code=${r[0]} added=${r[1]} updated=${r[2]} unchanged=${r[3]} failed=${r[4]} " +
            "missing=${r[5]} cancelled=${r[6]} in $coreMs ms")
        return mapOf(
            "code" to r[0], "added" to r[1], "updated" to r[2], "unchanged" to r[3], "failed" to r[4],
            "missing" to r[5], "cancelled" to r[6], "listed" to songs.size,
            "listingMs" to listingMs, "coreMs" to coreMs
        )
    }
}
