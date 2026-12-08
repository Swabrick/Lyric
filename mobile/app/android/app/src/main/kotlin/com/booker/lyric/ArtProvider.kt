package com.booker.lyric

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.media.MediaMetadataRetriever
import java.io.File
import java.io.FileOutputStream
import java.security.MessageDigest
import java.util.concurrent.Executors

/**
 * Cover art for the screens. One small JPEG per album (and size) is cut from the song's embedded picture or from a
 * cover file beside the song, kept in the cache folder, and handed back as a file path. Songs of one album share
 * one entry because the app asks with an album key. A song with no art is remembered too, so it is not read again.
 */
object ArtProvider {
    private val pool = Executors.newFixedThreadPool(2)

    private val folderNames = listOf(
        "cover.jpg", "cover.jpeg", "cover.png", "folder.jpg", "folder.jpeg", "folder.png",
        "front.jpg", "front.png", "albumart.jpg", "albumartsmall.jpg", "album.jpg", "album.png"
    )

    /** Calls [done] on a worker thread with the path of the cached image, or null when there is no art. */
    fun load(cacheDir: File, key: String, path: String, size: Int, done: (String?) -> Unit) {
        pool.execute {
            val found = try {
                loadBlocking(cacheDir, key, path, size)
            } catch (e: Throwable) {
                null
            }
            done(found)
        }
    }

    private fun loadBlocking(cacheDir: File, key: String, path: String, size: Int): String? {
        val dir = File(cacheDir, "art2").apply { mkdirs() }
        val name = sha1(key)
        val image = File(dir, "${name}_$size.jpg")
        val none = File(dir, "$name.none")
        if (image.exists() && image.length() > 0) return image.absolutePath
        if (none.exists()) return null

        val bitmap = decode(path, size)
        if (bitmap == null) {
            none.createNewFile()
            return null
        }
        val temp = File(dir, "${name}_$size.tmp")
        FileOutputStream(temp).use { bitmap.compress(Bitmap.CompressFormat.JPEG, 94, it) }
        bitmap.recycle()
        if (!temp.renameTo(image)) {
            temp.delete()
            return null
        }
        return image.absolutePath
    }

    private fun decode(path: String, size: Int): Bitmap? {
        val embedded = embeddedPicture(path)
        if (embedded != null) {
            decodeBytes(embedded, size)?.let { return it }
        }
        val folder = File(path).parentFile ?: return null
        val files = folder.listFiles() ?: return null
        for (wanted in folderNames) {
            val match = files.firstOrNull { it.name.equals(wanted, ignoreCase = true) } ?: continue
            decodeFile(match, size)?.let { return it }
        }
        return null
    }

    private fun embeddedPicture(path: String): ByteArray? {
        val retriever = MediaMetadataRetriever()
        return try {
            retriever.setDataSource(path)
            retriever.embeddedPicture
        } catch (e: Exception) {
            null
        } finally {
            try {
                retriever.release()
            } catch (_: Exception) {
            }
        }
    }

    private fun decodeBytes(bytes: ByteArray, size: Int): Bitmap? {
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeByteArray(bytes, 0, bytes.size, bounds)
        val options = BitmapFactory.Options().apply { inSampleSize = sampleSize(bounds.outWidth, bounds.outHeight, size) }
        return scaled(BitmapFactory.decodeByteArray(bytes, 0, bytes.size, options), size)
    }

    private fun decodeFile(file: File, size: Int): Bitmap? {
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeFile(file.absolutePath, bounds)
        val options = BitmapFactory.Options().apply { inSampleSize = sampleSize(bounds.outWidth, bounds.outHeight, size) }
        return scaled(BitmapFactory.decodeFile(file.absolutePath, options), size)
    }

    // The largest power of two that still leaves the picture at least [size] on its longer side.
    private fun sampleSize(width: Int, height: Int, size: Int): Int {
        var sample = 1
        var longest = maxOf(width, height)
        while (longest / 2 >= size) {
            longest /= 2
            sample *= 2
        }
        return sample
    }

    // Pictures taken from music videos often come as a square with the frame in the middle and black bars above and
    // below. Cut the bars off so the cover fills its frame. Only clearly black, full-width bars are cut, and only
    // when what is left is wide like a video frame, so a dark album cover is never cropped.
    private fun trimBlackBars(source: Bitmap): Bitmap {
        val w = source.width
        val h = source.height
        if (w < 96 || h < 96) return source
        val step = maxOf(1, w / 48)
        fun rowIsBlack(y: Int): Boolean {
            var x = 0
            while (x < w) {
                val p = source.getPixel(x, y)
                val luma = (((p shr 16) and 0xFF) * 3 + ((p shr 8) and 0xFF) * 6 + (p and 0xFF)) / 10
                if (luma > 22) return false
                x += step
            }
            return true
        }
        var top = 0
        while (top < h / 2 && rowIsBlack(top)) top++
        var bottom = h - 1
        while (bottom > h / 2 && rowIsBlack(bottom)) bottom--
        val keptHeight = bottom - top + 1
        val removed = h - keptHeight
        if (removed < h * 0.06) return source                  // no real bars
        if (w.toFloat() / keptHeight < 1.4f) return source     // not a video frame: leave the picture alone
        return Bitmap.createBitmap(source, 0, top, w, keptHeight)
    }

    private fun scaled(input: Bitmap?, size: Int): Bitmap? {
        if (input == null) return null
        val source = trimBlackBars(input)
        if (source !== input) input.recycle()
        val longest = maxOf(source.width, source.height)
        if (longest <= size) return source
        val factor = size.toFloat() / longest
        val result = Bitmap.createScaledBitmap(
            source,
            maxOf(1, (source.width * factor).toInt()),
            maxOf(1, (source.height * factor).toInt()),
            true
        )
        if (result !== source) source.recycle()
        return result
    }

    private fun sha1(text: String): String =
        MessageDigest.getInstance("SHA-1").digest(text.toByteArray(Charsets.UTF_8))
            .joinToString("") { "%02x".format(it) }
}
