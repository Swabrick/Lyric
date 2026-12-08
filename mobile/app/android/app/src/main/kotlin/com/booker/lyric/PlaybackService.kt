package com.booker.lyric

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.media.AudioManager
import android.os.Looper
import android.util.Log
import androidx.annotation.OptIn
import androidx.media3.common.util.UnstableApi
import androidx.media3.session.MediaSession
import androidx.media3.session.MediaSessionService

/** Media3 session service: media notification, lock screen, headset buttons and audio focus. */
@OptIn(UnstableApi::class)
class PlaybackService : MediaSessionService() {

    private var session: MediaSession? = null
    private var focus: AudioFocusController? = null

    private val noisyReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context?, intent: Intent?) {
            if (intent?.action == AudioManager.ACTION_AUDIO_BECOMING_NOISY) {
                focus?.onBecomingNoisy()
            }
        }
    }

    override fun onCreate() {
        super.onCreate()
        Log.i(TAG, "onCreate")
        // The service can be started by a Bluetooth or lock-screen button with no app screen: make the engine usable.
        EngineHolder.prepare(filesDir)
        session = MediaSession.Builder(this, LyricPlayer(Looper.getMainLooper())).build()
        // No MediaController binds to this service, so onGetSession is never called.
        // The session must be added explicitly or Media3 shows no notification.
        session?.let { addSession(it) }

        focus = AudioFocusController(this).also {
            EngineHolder.focus = it
            it.start()
        }
        registerReceiver(noisyReceiver, IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY))
    }

    override fun onGetSession(controllerInfo: MediaSession.ControllerInfo): MediaSession? = session

    override fun onTaskRemoved(rootIntent: Intent?) {
        // Keep playing when the app is swiped away; stop the service only if paused.
        val player = session?.player
        if (player == null || !player.playWhenReady) {
            stopSelf()
        }
    }

    override fun onDestroy() {
        Log.i(TAG, "onDestroy")
        unregisterReceiver(noisyReceiver)
        focus?.stop()
        EngineHolder.focus = null
        focus = null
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
