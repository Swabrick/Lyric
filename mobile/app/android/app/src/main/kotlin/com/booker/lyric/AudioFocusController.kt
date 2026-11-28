package com.booker.lyric

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.os.Handler
import android.os.Looper
import android.util.Log

/**
 * Android audio focus and headphone-unplug rules (TRD 6.1, PRD FR-PB-03 and FR-PB-04).
 * The engine is the source of truth for play state; this class watches it and sends
 * pause, resume and volume commands.
 */
class AudioFocusController(context: Context) {

    private val audioManager = context.getSystemService(AudioManager::class.java)
    private val handler = Handler(Looper.getMainLooper())

    private var hasFocus = false
    private var resumeOnGain = false
    private var ducked = false
    private var running = false

    private val request: AudioFocusRequest = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
        .setAudioAttributes(
            AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_MEDIA)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                .build()
        )
        .setOnAudioFocusChangeListener({ change -> onFocusChange(change) }, handler)
        .setWillPauseWhenDucked(false)
        .build()

    private val tick = object : Runnable {
        override fun run() {
            if (!running) return
            watchEngine()
            handler.postDelayed(this, POLL_MS)
        }
    }

    fun start() {
        running = true
        handler.post(tick)
    }

    fun stop() {
        running = false
        handler.removeCallbacks(tick)
        if (hasFocus || resumeOnGain) {
            audioManager.abandonAudioFocusRequest(request)
        }
        hasFocus = false
        resumeOnGain = false
        restoreVolume()
    }

    /** The user paused on purpose: never resume by ourselves after an interruption. */
    fun userPaused() {
        resumeOnGain = false
    }

    /** Headphones unplugged or Bluetooth route lost. Pause and never auto-resume. */
    fun onBecomingNoisy() {
        val h = EngineHolder.handle
        if (h == 0L) return
        resumeOnGain = false
        if (NativeEngine.state(h) == STATE_PLAYING) {
            Log.i(TAG, "becoming noisy: pausing")
            NativeEngine.pause(h)
        }
    }

    private fun watchEngine() {
        val h = EngineHolder.handle
        if (h == 0L) return
        val state = NativeEngine.state(h)
        if (state == STATE_PLAYING && !hasFocus) {
            val result = audioManager.requestAudioFocus(request)
            if (result == AudioManager.AUDIOFOCUS_REQUEST_GRANTED) {
                hasFocus = true
                resumeOnGain = false
                Log.i(TAG, "focus granted")
            } else {
                Log.i(TAG, "focus denied: pausing")
                NativeEngine.pause(h)
            }
        } else if (state != STATE_PLAYING && hasFocus && !resumeOnGain) {
            audioManager.abandonAudioFocusRequest(request)
            hasFocus = false
            restoreVolume()
            Log.i(TAG, "focus abandoned")
        }
    }

    private fun onFocusChange(change: Int) {
        val h = EngineHolder.handle
        if (h == 0L) return
        val playing = NativeEngine.state(h) == STATE_PLAYING
        when (change) {
            AudioManager.AUDIOFOCUS_GAIN -> {
                Log.i(TAG, "focus gain (resumeOnGain=$resumeOnGain)")
                hasFocus = true
                restoreVolume()
                if (resumeOnGain) {
                    resumeOnGain = false
                    NativeEngine.resume(h)
                }
            }
            AudioManager.AUDIOFOCUS_LOSS -> {
                Log.i(TAG, "focus loss: pausing for good")
                hasFocus = false
                resumeOnGain = false
                restoreVolume()
                NativeEngine.pause(h)
            }
            AudioManager.AUDIOFOCUS_LOSS_TRANSIENT -> {
                Log.i(TAG, "focus loss transient (wasPlaying=$playing)")
                hasFocus = false
                if (playing) {
                    resumeOnGain = true
                    NativeEngine.pause(h)
                }
            }
            AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK -> {
                Log.i(TAG, "focus duck")
                if (playing) {
                    ducked = true
                    NativeEngine.setVolume(h, DUCK_VOLUME)
                }
            }
        }
    }

    private fun restoreVolume() {
        if (ducked) {
            ducked = false
            val h = EngineHolder.handle
            if (h != 0L) NativeEngine.setVolume(h, 1.0f)
        }
    }

    private companion object {
        const val TAG = "LyricFocus"
        const val POLL_MS = 250L
        const val DUCK_VOLUME = 0.2f
        const val STATE_PLAYING = 1
    }
}
