package com.neonvelocity.game

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.media.projection.MediaProjectionManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import androidx.activity.ComponentActivity
import androidx.activity.result.ActivityResultLauncher
import androidx.activity.result.contract.ActivityResultContracts
import androidx.core.content.ContextCompat
import kotlin.math.abs

class AudioCaptureManager(
    private val activity: ComponentActivity,
    private val onPcmAvailable: (samples: ShortArray, sampleCount: Int, sampleRateHz: Int) -> Unit,
    private val onStatusChanged: (active: Boolean, reason: String) -> Unit
) {
    companion object {
        private const val WATCHDOG_INTERVAL_MS = 250L
        private const val SILENCE_TIMEOUT_MS = 2000L
        private const val SILENCE_AMPLITUDE_THRESHOLD = 4
    }

    private val mainHandler = Handler(Looper.getMainLooper())
    private var projectionLauncher: ActivityResultLauncher<Intent>? = null

    @Volatile
    private var destroyed = false
    @Volatile
    private var captureActive = false
    @Volatile
    private var playbackActive = false
    @Volatile
    private var lastNonSilentMs = 0L
    @Volatile
    private var playbackActiveStartMs = 0L
    @Volatile
    private var watchdogRunning = false
    @Volatile
    private var suppressNextStopStatus = false

    private val watchdogRunnable = object : Runnable {
        override fun run() {
            if (destroyed || !captureActive || !playbackActive) {
                watchdogRunning = false
                return
            }
            val now = SystemClock.elapsedRealtime()
            val baselineMs = maxOf(lastNonSilentMs, playbackActiveStartMs)
            if (now - baselineMs > SILENCE_TIMEOUT_MS) {
                watchdogRunning = false
                handleSilentFallback()
                return
            }
            mainHandler.postDelayed(this, WATCHDOG_INTERVAL_MS)
        }
    }

    private val serviceListener = object : AudioCaptureService.CaptureListener {
        override fun onPcmData(samples: ShortArray, sampleCount: Int, sampleRateHz: Int) {
            if (destroyed) return
            val count = sampleCount.coerceAtMost(samples.size)
            for (i in 0 until count) {
                if (abs(samples[i].toInt()) > SILENCE_AMPLITUDE_THRESHOLD) {
                    lastNonSilentMs = SystemClock.elapsedRealtime()
                    break
                }
            }
            onPcmAvailable(samples, count, sampleRateHz)
        }

        override fun onCaptureStarted() {
            if (destroyed) return
            val now = SystemClock.elapsedRealtime()
            suppressNextStopStatus = false
            captureActive = true
            lastNonSilentMs = now
            if (playbackActive) {
                playbackActiveStartMs = now
            }
            mainHandler.post {
                if (destroyed) return@post
                onStatusChanged(true, "Live Audio Capture Active")
                startWatchdogIfNeeded()
            }
        }

        override fun onCaptureStopped(reason: String) {
            if (destroyed) return
            captureActive = false
            val suppressed = suppressNextStopStatus
            suppressNextStopStatus = false
            mainHandler.post {
                if (destroyed) return@post
                stopWatchdog()
                if (!suppressed) {
                    onStatusChanged(false, reason)
                }
            }
        }
    }

    fun register() {
        AudioCaptureService.setListener(serviceListener)
        projectionLauncher = activity.registerForActivityResult(
            ActivityResultContracts.StartActivityForResult()
        ) { result ->
            if (destroyed || activity.isFinishing || activity.isDestroyed) {
                return@registerForActivityResult
            }
            if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
                onStatusChanged(false, "Requires Android 10+ — Tap-BPM Sync")
                return@registerForActivityResult
            }
            val data = result.data
            if (result.resultCode != Activity.RESULT_OK || data == null) {
                captureActive = false
                onStatusChanged(false, "Capture Permission Declined — Tap-BPM Sync")
                return@registerForActivityResult
            }

            AudioCaptureService.setListener(serviceListener)
            val serviceIntent = Intent(activity, AudioCaptureService::class.java).apply {
                action = AudioCaptureService.ACTION_START
                putExtra(AudioCaptureService.EXTRA_RESULT_CODE, result.resultCode)
                putExtra(AudioCaptureService.EXTRA_RESULT_DATA, data)
            }
            try {
                ContextCompat.startForegroundService(activity, serviceIntent)
            } catch (_: Exception) {
                captureActive = false
                onStatusChanged(false, "Capture service blocked — Tap-BPM Sync")
            }
        }
    }

    fun requestCapturePermission() {
        if (destroyed || activity.isFinishing || activity.isDestroyed) return
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
            onStatusChanged(false, "Requires Android 10+ — Tap-BPM Sync")
            return
        }
        val launcher = projectionLauncher
        if (launcher == null) {
            onStatusChanged(false, "AudioCaptureManager not registered")
            return
        }
        val manager = activity.getSystemService(Context.MEDIA_PROJECTION_SERVICE)
            as? MediaProjectionManager
        if (manager == null) {
            onStatusChanged(false, "MediaProjection unavailable — Tap-BPM Sync")
            return
        }
        try {
            launcher.launch(manager.createScreenCaptureIntent())
        } catch (_: Exception) {
            onStatusChanged(false, "Capture prompt unavailable — Tap-BPM Sync")
        }
    }

    fun stopCapture() {
        val wasActive = captureActive
        captureActive = false
        stopWatchdog()
        if (wasActive && !destroyed) {
            suppressNextStopStatus = true
        }
        try {
            activity.stopService(Intent(activity, AudioCaptureService::class.java))
        } catch (_: Exception) {
        }
        if (wasActive && !destroyed) {
            mainHandler.post {
                if (!destroyed) {
                    onStatusChanged(false, "Capture stopped")
                }
            }
        }
    }

    fun notifyPlaybackState(isPlaying: Boolean) {
        playbackActive = isPlaying
        if (isPlaying) {
            val now = SystemClock.elapsedRealtime()
            playbackActiveStartMs = now
            lastNonSilentMs = now
            if (Looper.myLooper() == Looper.getMainLooper()) {
                if (!destroyed) {
                    startWatchdogIfNeeded()
                }
            } else {
                mainHandler.post {
                    if (!destroyed && playbackActive) {
                        startWatchdogIfNeeded()
                    }
                }
            }
        } else {
            if (Looper.myLooper() == Looper.getMainLooper()) {
                stopWatchdog()
            } else {
                mainHandler.post {
                    stopWatchdog()
                }
            }
        }
    }

    fun isCaptureActive(): Boolean = captureActive

    fun destroy() {
        destroyed = true
        playbackActive = false
        AudioCaptureService.setListener(null)
        stopCapture()
        mainHandler.removeCallbacksAndMessages(null)
    }

    private fun startWatchdogIfNeeded() {
        if (destroyed || !captureActive || !playbackActive || watchdogRunning) return
        watchdogRunning = true
        mainHandler.postDelayed(watchdogRunnable, WATCHDOG_INTERVAL_MS)
    }

    private fun stopWatchdog() {
        watchdogRunning = false
        mainHandler.removeCallbacks(watchdogRunnable)
    }

    private fun handleSilentFallback() {
        if (destroyed || !captureActive) return
        captureActive = false
        suppressNextStopStatus = true
        try {
            activity.stopService(Intent(activity, AudioCaptureService::class.java))
        } catch (_: Exception) {
        }
        onStatusChanged(false, "OEM Audio Capture Silent (>2.0s) — Tap-BPM Sync")
    }
}
