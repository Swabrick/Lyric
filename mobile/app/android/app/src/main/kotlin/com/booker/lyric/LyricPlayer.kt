package com.booker.lyric

import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import androidx.annotation.OptIn
import androidx.media3.common.MediaMetadata
import androidx.media3.common.PlaybackException
import androidx.media3.common.Player
import androidx.media3.common.SimpleBasePlayer
import androidx.media3.common.util.UnstableApi
import com.google.common.util.concurrent.Futures
import com.google.common.util.concurrent.ListenableFuture
import org.json.JSONException
import org.json.JSONObject

/**
 * Adapts the Lyric engine to Media3's Player interface, which is what gives us the
 * lock-screen player, notification buttons and headset/Bluetooth button handling.
 * The engine stays the single source of truth; this class only reads it and forwards commands.
 */
@OptIn(UnstableApi::class)
class LyricPlayer(looper: Looper) : SimpleBasePlayer(looper) {

    private val handler = Handler(looper)
    private var released = false

    // One exception object for the whole time an error stands, so Media3 reports it once, not every second.
    private var shownError: PlaybackException? = null

    private class TrackInfo(
        val path: String,
        val title: String,
        val artist: String,
        val album: String,
        val hasPrevious: Boolean = false,
        val hasNext: Boolean = false
    )

    /** What the last run left behind (playback.json), shown paused until a play button starts it. */
    private class SavedInfo(val title: String, val artist: String, val album: String, val durationMs: Long, val positionMs: Long)

    private var saved: SavedInfo? = null
    private var savedLoaded = false

    private fun loadSaved(): SavedInfo? {
        if (!savedLoaded) {
            savedLoaded = true
            saved = try {
                val file = java.io.File(EngineHolder.stateFile)
                if (!file.exists()) {
                    null
                } else {
                    val root = JSONObject(file.readText())
                    val track = root.getJSONObject("track")
                    if (track.optString("path").isEmpty()) {
                        null
                    } else {
                        SavedInfo(
                            track.optString("title"), track.optString("artist"), track.optString("album"),
                            track.optLong("durationMs", 0L), root.optLong("positionMs", 0L)
                        )
                    }
                }
            } catch (e: Exception) {
                null
            }
        }
        return saved
    }

    // Index of the current song inside the window handed to Media3 (see getState).
    private var currentWindowIndex = 0

    // The core's answer is parsed only when it changes (a new song), not on every poll.
    private var lastTrackJson = ""
    private var lastTrack = TrackInfo("", "", "", "")

    private fun currentTrack(handle: Long): TrackInfo {
        val json = String(NativeEngine.currentTrack(handle), Charsets.UTF_8)
        if (json != lastTrackJson) {
            lastTrackJson = json
            lastTrack = try {
                val o = JSONObject(json)
                TrackInfo(
                    o.optString("path"), o.optString("title"), o.optString("artist"), o.optString("album"),
                    o.optBoolean("hasPrevious", false), o.optBoolean("hasNext", false)
                )
            } catch (e: JSONException) {
                TrackInfo("", "", "", "")
            }
        }
        return lastTrack
    }

    // What the last getState saw, to decide how closely to watch the engine (see nextPollDelay).
    private var lastPlaying = false
    private var lastPositionMs = 0L
    private var lastDurationMs = 0L
    private var fastUntilMs = 0L

    private val ticker = object : Runnable {
        override fun run() {
            if (released) return
            invalidateState()
            handler.postDelayed(this, nextPollDelay())
        }
    }

    /**
     * One second normally. 40 ms while a change is expected: just after a command was sent to the engine, and
     * through the last seconds of every song, so the title and buttons change when the sound does, not up to a
     * second later.
     */
    private fun nextPollDelay(): Long {
        if (SystemClock.uptimeMillis() < fastUntilMs) return FAST_POLL_MS
        if (lastPlaying && lastDurationMs > 0 && lastDurationMs - lastPositionMs < END_WINDOW_MS) return FAST_POLL_MS
        return POLL_MS
    }

    /** A command has just gone to the engine: watch it closely for a moment so the notification follows at once. */
    private fun pollFast(forMs: Long) {
        fastUntilMs = SystemClock.uptimeMillis() + forMs
        handler.removeCallbacks(ticker)
        handler.post(ticker)
    }

    init {
        handler.post(ticker)
    }

    override fun getState(): SimpleBasePlayer.State {
        val h = EngineHolder.handle
        val engineState = if (h != 0L) NativeEngine.state(h) else STATE_IDLE
        val durationMs = if (h != 0L) NativeEngine.durationMs(h) else 0L
        val positionMs = if (h != 0L) NativeEngine.positionMs(h) else 0L
        lastPlaying = engineState == STATE_PLAYING
        lastPositionMs = positionMs
        lastDurationMs = durationMs

        // With the engine idle, the song of the last run is offered paused: a play button (notification, lock screen,
        // Bluetooth) then starts it again where it was. As soon as the engine is busy the file is read afresh next time.
        val restored = if (engineState == STATE_IDLE && h != 0L) loadSaved() else null.also { savedLoaded = false }
        if (restored != null) return restoredState(restored)

        // What the queue allows comes from the core (queue position of the audible song).
        val track = if (h != 0L && durationMs > 0) currentTrack(h) else null
        val commandList = mutableListOf(
            Player.COMMAND_PLAY_PAUSE,
            Player.COMMAND_PREPARE,
            Player.COMMAND_STOP,
            Player.COMMAND_SEEK_IN_CURRENT_MEDIA_ITEM,
            Player.COMMAND_GET_CURRENT_MEDIA_ITEM,
            Player.COMMAND_GET_TIMELINE,
            Player.COMMAND_GET_METADATA
        )
        if (track != null) {
            // Previous always works: after 3 s it restarts the song, before that it goes back (or restarts on the first song).
            commandList.add(Player.COMMAND_SEEK_TO_PREVIOUS)
            if (track.hasPrevious) commandList.add(Player.COMMAND_SEEK_TO_PREVIOUS_MEDIA_ITEM)
            if (track.hasNext) {
                commandList.add(Player.COMMAND_SEEK_TO_NEXT)
                commandList.add(Player.COMMAND_SEEK_TO_NEXT_MEDIA_ITEM)
            }
        }
        val commands = Player.Commands.Builder().addAll(*commandList.toIntArray()).build()

        val playbackState = when (engineState) {
            STATE_PLAYING, STATE_PAUSED -> Player.STATE_READY
            STATE_FINISHED -> Player.STATE_ENDED
            else -> Player.STATE_IDLE
        }

        val builder = SimpleBasePlayer.State.Builder()
            .setAvailableCommands(commands)
            .setPlayWhenReady(
                engineState == STATE_PLAYING,
                Player.PLAY_WHEN_READY_CHANGE_REASON_USER_REQUEST
            )
            .setPlaybackState(playbackState)

        if (engineState == STATE_ERROR && h != 0L) {
            // The song never played (missing, damaged or unsupported). Media3 shows idle with an error.
            val error = shownError ?: PlaybackException(
                NativeEngine.lastError(h),
                null,
                if (NativeEngine.errorCode(h) == ERR_OPEN) PlaybackException.ERROR_CODE_IO_FILE_NOT_FOUND
                else PlaybackException.ERROR_CODE_DECODING_FAILED
            ).also { shownError = it }
            builder.setPlayerError(error)
        } else {
            shownError = null
        }

        if (durationMs > 0) {
            // Title, artist and album come from the core, so they follow the queue by themselves. A song that
            // is not in the library falls back to what the app last told us (EngineHolder).
            val metadata = MediaMetadata.Builder()
                .setTitle((track?.title ?: "").ifEmpty { EngineHolder.title })
                .setArtist((track?.artist ?: "").ifEmpty { EngineHolder.artist })
                .setAlbumTitle(track?.album?.takeIf { it.isNotEmpty() })
                .build()
            val item = SimpleBasePlayer.MediaItemData.Builder((track?.path ?: "").ifEmpty { "current" })
                .setDurationUs(durationMs * 1000L)
                .setMediaMetadata(metadata)
                .build()
            // Media3 only offers Next and Previous when the playlist has a neighbour, so the player shows a small
            // window of the queue: a placeholder before and after the current song, when the queue has them.
            // The core owns the real queue; the placeholders carry no data.
            val window = ArrayList<SimpleBasePlayer.MediaItemData>(3)
            if (track?.hasPrevious == true) window.add(SimpleBasePlayer.MediaItemData.Builder("previous").build())
            currentWindowIndex = window.size
            window.add(item)
            if (track?.hasNext == true) window.add(SimpleBasePlayer.MediaItemData.Builder("next").build())
            builder.setPlaylist(window)
                .setCurrentMediaItemIndex(currentWindowIndex)
                .setContentPositionMs(positionMs)
        }
        return builder.build()
    }

    /** The player's state while the engine is idle and the last run's song is remembered: that song, paused. */
    private fun restoredState(info: SavedInfo): SimpleBasePlayer.State {
        val commands = Player.Commands.Builder().addAll(
            Player.COMMAND_PLAY_PAUSE,
            Player.COMMAND_PREPARE,
            Player.COMMAND_GET_CURRENT_MEDIA_ITEM,
            Player.COMMAND_GET_TIMELINE,
            Player.COMMAND_GET_METADATA
        ).build()
        val metadata = MediaMetadata.Builder()
            .setTitle(info.title)
            .setArtist(info.artist)
            .setAlbumTitle(info.album.takeIf { it.isNotEmpty() })
            .build()
        val item = SimpleBasePlayer.MediaItemData.Builder("restored")
            .setDurationUs(if (info.durationMs > 0) info.durationMs * 1000L else androidx.media3.common.C.TIME_UNSET)
            .setMediaMetadata(metadata)
            .build()
        return SimpleBasePlayer.State.Builder()
            .setAvailableCommands(commands)
            .setPlayWhenReady(false, Player.PLAY_WHEN_READY_CHANGE_REASON_USER_REQUEST)
            .setPlaybackState(Player.STATE_READY)
            .setPlaylist(listOf(item))
            .setCurrentMediaItemIndex(0)
            .setContentPositionMs(info.positionMs)
            .build()
    }

    override fun handleSetPlayWhenReady(playWhenReady: Boolean): ListenableFuture<*> {
        val h = EngineHolder.handle
        if (h != 0L) {
            if (playWhenReady && NativeEngine.state(h) == STATE_IDLE && EngineHolder.stateFile.isNotEmpty()) {
                // Nothing is loaded: start the song of the last run, with the sound as it was left.
                NativeEngine.resumeSaved(
                    h,
                    EngineHolder.stateFile.toByteArray(Charsets.UTF_8),
                    EngineHolder.soundFile.toByteArray(Charsets.UTF_8)
                )
                savedLoaded = false
            } else if (playWhenReady) {
                NativeEngine.resume(h)
            } else {
                EngineHolder.focus?.userPaused()
                NativeEngine.pause(h)
            }
            pollFast(500L)
        }
        return Futures.immediateVoidFuture()
    }

    override fun handleSeek(
        mediaItemIndex: Int,
        positionMs: Long,
        seekCommand: Int
    ): ListenableFuture<*> {
        val h = EngineHolder.handle
        if (h != 0L) {
            when {
                // The target is a neighbour in the window: that is the Next or Previous button, or a headset press.
                mediaItemIndex > currentWindowIndex -> NativeEngine.next(h)
                mediaItemIndex < currentWindowIndex -> NativeEngine.previous(h)
                // The same song: a seek within it (a position of "unset" means the start).
                else -> NativeEngine.seekMs(h, if (positionMs < 0) 0L else positionMs)
            }
            pollFast(1500L)
        }
        return Futures.immediateVoidFuture()
    }

    override fun handlePrepare(): ListenableFuture<*> = Futures.immediateVoidFuture()

    override fun handleStop(): ListenableFuture<*> {
        val h = EngineHolder.handle
        if (h != 0L) NativeEngine.stop(h)
        return Futures.immediateVoidFuture()
    }

    override fun handleRelease(): ListenableFuture<*> {
        released = true
        handler.removeCallbacks(ticker)
        return Futures.immediateVoidFuture()
    }

    private companion object {
        const val POLL_MS = 1000L
        const val FAST_POLL_MS = 40L
        const val END_WINDOW_MS = 4000L

        // Values of lyric_get_state in lyric_c.h
        const val STATE_IDLE = 0
        const val STATE_PLAYING = 1
        const val STATE_PAUSED = 2
        const val STATE_FINISHED = 3
        const val STATE_ERROR = 4

        // Values of the error codes in lyric_c.h
        const val ERR_OPEN = 5
    }
}
