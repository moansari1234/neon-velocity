package com.neonvelocity.game

import android.content.Context
import android.os.Build
import android.os.Bundle
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.util.Log
import android.view.WindowManager
import android.widget.Toast
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import com.google.androidgamesdk.GameActivity

class MainActivity : GameActivity() {

    companion object {
        private const val TAG = "NeonMainActivity"

        init {
            System.loadLibrary("neonvelocity")
        }
    }

    @Volatile
    private var nativeBridgeReady = false

    private lateinit var localAudioPicker: LocalAudioPicker
    private lateinit var youtubeOverlay: YouTubePlayerOverlay
    private lateinit var audioCaptureManager: AudioCaptureManager

    private external fun nativeOnLocalAudioSelected(filePath: String, displayName: String)
    private external fun nativePushLiveAudioPcm(samples: ShortArray, sampleCount: Int, sampleRate: Int)
    private external fun nativeOnYouTubeStateChanged(
        state: Int,
        currentTimeSec: Float,
        durationSec: Float,
        title: String
    )
    private external fun nativeOnAudioCaptureStatus(active: Boolean, reason: String)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            window.attributes = window.attributes.apply {
                layoutInDisplayCutoutMode =
                    WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
            }
        }
        applyImmersiveMode()

        localAudioPicker = LocalAudioPicker(
            activity = this,
            onAudioSelected = { filePath, displayName ->
                if (nativeBridgeReady) {
                    nativeOnLocalAudioSelected(filePath, displayName)
                }
            },
            onSelectionFailed = { reason ->
                Log.w(TAG, "LocalAudioPicker failed: $reason")
                Toast.makeText(this, reason, Toast.LENGTH_SHORT).show()
            }
        ).also { it.register() }

        audioCaptureManager = AudioCaptureManager(
            activity = this,
            onPcmAvailable = { samples, sampleCount, sampleRateHz ->
                if (nativeBridgeReady && sampleCount > 0) {
                    nativePushLiveAudioPcm(samples, sampleCount, sampleRateHz)
                }
            },
            onStatusChanged = { active, reason ->
                if (nativeBridgeReady) {
                    nativeOnAudioCaptureStatus(active, reason)
                }
            }
        ).also { it.register() }

        youtubeOverlay = YouTubePlayerOverlay(
            activity = this,
            callback = object : YouTubePlayerOverlay.Callback {
                override fun onYouTubeStateChanged(
                    state: Int,
                    currentTimeSec: Float,
                    durationSec: Float,
                    title: String
                ) {
                    audioCaptureManager.notifyPlaybackState(state == YouTubePlayerOverlay.STATE_PLAYING)
                    if (nativeBridgeReady) {
                        nativeOnYouTubeStateChanged(state, currentTimeSec, durationSec, title)
                    }
                }
            }
        )

        nativeBridgeReady = true
    }

    override fun onResume() {
        super.onResume()
        if (::youtubeOverlay.isInitialized) {
            youtubeOverlay.onResume()
        }
    }

    override fun onPause() {
        if (::youtubeOverlay.isInitialized) {
            youtubeOverlay.onPause()
        }
        super.onPause()
    }

    override fun onDestroy() {
        nativeBridgeReady = false
        if (::localAudioPicker.isInitialized) {
            localAudioPicker.shutdown()
        }
        if (::audioCaptureManager.isInitialized) {
            audioCaptureManager.destroy()
        }
        if (::youtubeOverlay.isInitialized) {
            youtubeOverlay.destroy()
        }
        super.onDestroy()
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) {
            applyImmersiveMode()
        }
    }

    private fun applyImmersiveMode() {
        WindowCompat.setDecorFitsSystemWindows(window, false)
        val controller = WindowInsetsControllerCompat(window, window.decorView)
        controller.systemBarsBehavior =
            WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        controller.hide(WindowInsetsCompat.Type.systemBars())
    }

    @Suppress("unused")
    fun openLocalAudioPicker() {
        runOnUiThread {
            if (!isFinishing && !isDestroyed && ::localAudioPicker.isInitialized) {
                localAudioPicker.launch()
            }
        }
    }

    @Suppress("unused")
    fun openYouTubePlayer(videoIdOrUrl: String) {
        runOnUiThread {
            if (!isFinishing && !isDestroyed && ::youtubeOverlay.isInitialized) {
                youtubeOverlay.open(videoIdOrUrl)
            }
        }
    }

    @Suppress("unused")
    fun controlYouTubePlayer(action: String) {
        runOnUiThread {
            if (!isFinishing && !isDestroyed && ::youtubeOverlay.isInitialized) {
                youtubeOverlay.control(action)
            }
        }
    }

    @Suppress("unused")
    fun requestAudioCapturePermission() {
        runOnUiThread {
            if (!isFinishing && !isDestroyed && ::audioCaptureManager.isInitialized) {
                audioCaptureManager.requestCapturePermission()
            }
        }
    }

    @Suppress("unused")
    fun stopAudioCapture() {
        runOnUiThread {
            if (::audioCaptureManager.isInitialized) {
                audioCaptureManager.stopCapture()
            }
        }
    }

    @Suppress("unused")
    fun triggerHapticFeedback(intensity: Int) {
        val clampedAmplitude = intensity.coerceIn(1, 255)
        val vibrator: Vibrator? = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            val vm = getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as? VibratorManager
            vm?.defaultVibrator
        } else {
            @Suppress("DEPRECATION")
            getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
        }
        vibrator?.let {
            if (it.hasVibrator()) {
                it.vibrate(VibrationEffect.createOneShot(18L, clampedAmplitude))
            }
        }
    }
}
