package com.booker.lyric

import android.Manifest
import android.content.Intent
import android.os.Build
import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.plugin.common.MethodChannel

class MainActivity : FlutterActivity() {

    override fun configureFlutterEngine(flutterEngine: FlutterEngine) {
        super.configureFlutterEngine(flutterEngine)
        MethodChannel(flutterEngine.dartExecutor.binaryMessenger, CHANNEL)
            .setMethodCallHandler { call, result ->
                when (call.method) {
                    // Returns the address of the shared engine and starts the playback service.
                    "engine" -> {
                        if (Build.VERSION.SDK_INT >= 33) {
                            requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), 1)
                        }
                        val handle = EngineHolder.getOrCreate()
                        startService(Intent(this, PlaybackService::class.java))
                        result.success(handle)
                    }
                    "nowPlaying" -> {
                        EngineHolder.title = call.argument<String>("title") ?: "Lyric"
                        EngineHolder.artist = call.argument<String>("artist") ?: ""
                        result.success(null)
                    }
                    "stopService" -> {
                        stopService(Intent(this, PlaybackService::class.java))
                        result.success(null)
                    }
                    else -> result.notImplemented()
                }
            }
    }

    private companion object {
        const val CHANNEL = "com.booker.lyric/playback"
    }
}
