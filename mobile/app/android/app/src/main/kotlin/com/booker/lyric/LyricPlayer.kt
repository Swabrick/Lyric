package com.booker.lyric

import android.os.Handler
import android.os.Looper
import androidx.annotation.OptIn
import androidx.media3.common.MediaMetadata
import androidx.media3.common.PlaybackException
import androidx.media3.common.Player
import androidx.media3.common.SimpleBasePlayer
import androidx.media3.common.util.UnstableApi
import com.google.common.util.concurrent.Futures
import com.google.common.util.concurrent.ListenableFuture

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

    private val ticker = object : Runnable {
        override fun run() {
            if (released) return
            invalidateState()
            handler.postDelayed(this, POLL_MS)
        }
    }

    init {
        handler.post(ticker)
    }

    override fun getState(): SimpleBasePlayer.State {
        val h = EngineHolder.handle
        val engineState = if (h != 0L) NativeEngine.state(h) else STATE_IDLE
        val durationMs = if (h != 0L) NativeEngine.durationMs(h) else 0L
        val positionMs = if (h != 0L) NativeEngine.positionMs(h) else 0L

        val commands = Player.Commands.Builder()
            .addAll(
                Player.COMMAND_PLAY_PAUSE,
                Player.COMMAND_PREPARE,
                Player.COMMAND_STOP,
                Player.COMMAND_SEEK_IN_CURRENT_MEDIA_ITEM,
                Player.COMMAND_GET_CURRENT_MEDIA_ITEM,
                Player.COMMAND_GET_TIMELINE,
                Player.COMMAND_GET_METADATA
            )
            .build()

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
            val metadata = MediaMetadata.Builder()
                .setTitle(EngineHolder.title)
                .setArtist(EngineHolder.artist)
                .build()
            val item = SimpleBasePlayer.MediaItemData.Builder("current")
                .setDurationUs(durationMs * 1000L)
                .setMediaMetadata(metadata)
                .build()
            builder.setPlaylist(listOf(item))
                .setCurrentMediaItemIndex(0)
                .setContentPositionMs(positionMs)
        }
        return builder.build()
    }

    override fun handleSetPlayWhenReady(playWhenReady: Boolean): ListenableFuture<*> {
        val h = EngineHolder.handle
        if (h != 0L) {
            if (playWhenReady) {
                NativeEngine.resume(h)
            } else {
                EngineHolder.focus?.userPaused()
                NativeEngine.pause(h)
            }
        }
        return Futures.immediateVoidFuture()
    }

    override fun handleSeek(
        mediaItemIndex: Int,
        positionMs: Long,
        seekCommand: Int
    ): ListenableFuture<*> {
        val h = EngineHolder.handle
        if (h != 0L) NativeEngine.seekMs(h, positionMs)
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
