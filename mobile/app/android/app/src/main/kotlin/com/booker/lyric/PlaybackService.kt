package com.booker.lyric

import android.content.Intent
import android.os.Looper
import android.util.Log
import androidx.annotation.OptIn
import androidx.media3.common.Player
import androidx.media3.common.Timeline
import androidx.media3.common.util.UnstableApi
import androidx.media3.session.MediaSession
import androidx.media3.session.MediaSessionService

/** Media3 session service: media notification, lock screen and headset buttons. */
@OptIn(UnstableApi::class)
class PlaybackService : MediaSessionService() {

    private var session: MediaSession? = null

    override fun onCreate() {
        super.onCreate()
        Log.i(TAG, "onCreate")
        val player = LyricPlayer(Looper.getMainLooper())
        player.addListener(object : Player.Listener {
            override fun onPlaybackStateChanged(playbackState: Int) {
                Log.i(TAG, "player playbackState=$playbackState")
            }

            override fun onPlayWhenReadyChanged(playWhenReady: Boolean, reason: Int) {
                Log.i(TAG, "player playWhenReady=$playWhenReady")
            }

            override fun onTimelineChanged(timeline: Timeline, reason: Int) {
                Log.i(TAG, "player timeline windows=${timeline.windowCount}")
            }
        })
        session = MediaSession.Builder(this, player).build()
        session?.let { addSession(it) }
        Log.i(TAG, "session created and added to service")
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        Log.i(TAG, "onStartCommand")
        return super.onStartCommand(intent, flags, startId)
    }

    override fun onGetSession(controllerInfo: MediaSession.ControllerInfo): MediaSession? {
        Log.i(TAG, "onGetSession from ${controllerInfo.packageName}")
        return session
    }

    override fun onUpdateNotification(session: MediaSession, startInForegroundRequired: Boolean) {
        val p = session.player
        Log.i(
            TAG,
            "onUpdateNotification foregroundRequired=$startInForegroundRequired " +
                "state=${p.playbackState} playWhenReady=${p.playWhenReady} items=${p.mediaItemCount}"
        )
        super.onUpdateNotification(session, startInForegroundRequired)
    }

    override fun onTaskRemoved(rootIntent: Intent?) {
        // Keep playing when the app is swiped away; stop the service only if paused.
        val player = session?.player
        if (player == null || !player.playWhenReady) {
            stopSelf()
        }
    }

    override fun onDestroy() {
        Log.i(TAG, "onDestroy")
        session?.run {
            player.release()
            release()
        }
        session = null
        super.onDestroy()
    }

    private companion object {
        const val TAG = "LyricService"
    }
}
