package com.booker.lyric

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.provider.Settings
import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.plugin.common.MethodChannel
import java.io.File
import java.util.concurrent.Executors

class MainActivity : FlutterActivity() {

    private val background = Executors.newSingleThreadExecutor()
    private var pendingAudioRequest: MethodChannel.Result? = null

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
                        // The library database lives in the app's private files, next to the test songs.
                        NativeEngine.libraryOpen(handle, File(filesDir, "library.db").absolutePath.toByteArray(Charsets.UTF_8))
                        // The shuffle's memory (which songs were heard) lives in its own file next to it.
                        NativeEngine.queueOpen(handle, File(filesDir, "shuffle.db").absolutePath.toByteArray(Charsets.UTF_8))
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

                    // Where backups are kept: a folder the user can reach with a file manager or a USB cable.
                    "backupDir" -> {
                        val base = getExternalFilesDir(null) ?: filesDir
                        val dir = File(base, "backups")
                        dir.mkdirs()
                        result.success(dir.absolutePath)
                    }

                    // Cover art: the path of a cached JPEG for an album (or a song), or null when there is none.
                    "art" -> {
                        val key = call.argument<String>("key") ?: ""
                        val path = call.argument<String>("path") ?: ""
                        val size = call.argument<Int>("size") ?: 256
                        if (key.isEmpty() || path.isEmpty()) {
                            result.success(null)
                        } else {
                            ArtProvider.load(cacheDir, key, path, size) { file ->
                                runOnUiThread { result.success(file) }
                            }
                        }
                    }

                    // ---- Device music library ----
                    // "granted" or "denied" (the question has not been asked, or was refused once).
                    "audioPermissionStatus" -> result.success(if (hasAudioPermission()) "granted" else "denied")
                    // Shows the system dialog. Answers "granted", "denied" or "blocked" (refused for good:
                    // the dialog no longer appears and only the app settings can change it).
                    "requestAudioPermission" -> {
                        if (hasAudioPermission()) {
                            result.success("granted")
                        } else {
                            pendingAudioRequest?.success("denied") // an older question is overtaken
                            pendingAudioRequest = result
                            requestPermissions(arrayOf(audioPermission()), REQUEST_AUDIO)
                        }
                    }
                    "openAppSettings" -> {
                        startActivity(
                            Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:$packageName"))
                        )
                        result.success(null)
                    }
                    "scanMediaStore" -> {
                        if (!hasAudioPermission()) {
                            result.error("no_permission", "Music access has not been granted", null)
                        } else {
                            val appContext = applicationContext
                            background.execute {
                                try {
                                    val songs = MediaScanner.scan(appContext)
                                    runOnUiThread { result.success(songs) }
                                } catch (e: Exception) {
                                    runOnUiThread { result.error("scan_failed", e.message, null) }
                                }
                            }
                        }
                    }
                    // Reads the phone's music list and stores it in the core's library database.
                    "libraryScan" -> {
                        if (!hasAudioPermission()) {
                            result.error("no_permission", "Music access has not been granted", null)
                        } else {
                            val appContext = applicationContext
                            val handle = EngineHolder.getOrCreate()
                            background.execute {
                                try {
                                    val summary = MediaScanner.scanIntoLibrary(appContext, handle)
                                    runOnUiThread { result.success(summary) }
                                } catch (e: Exception) {
                                    runOnUiThread { result.error("scan_failed", e.message, null) }
                                }
                            }
                        }
                    }
                    else -> result.notImplemented()
                }
            }
    }

    override fun onRequestPermissionsResult(
        requestCode: Int,
        permissions: Array<out String>,
        grantResults: IntArray
    ) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == REQUEST_AUDIO) {
            val answer = when {
                hasAudioPermission() -> "granted"
                // Refused and the system will not ask again.
                !shouldShowRequestPermissionRationale(audioPermission()) -> "blocked"
                else -> "denied"
            }
            pendingAudioRequest?.success(answer)
            pendingAudioRequest = null
        }
    }

    override fun onDestroy() {
        background.shutdown()
        super.onDestroy()
    }

    private fun audioPermission(): String =
        if (Build.VERSION.SDK_INT >= 33) Manifest.permission.READ_MEDIA_AUDIO
        else Manifest.permission.READ_EXTERNAL_STORAGE

    private fun hasAudioPermission(): Boolean =
        checkSelfPermission(audioPermission()) == PackageManager.PERMISSION_GRANTED

    private companion object {
        const val CHANNEL = "com.booker.lyric/playback"
        const val REQUEST_AUDIO = 2
    }
}
