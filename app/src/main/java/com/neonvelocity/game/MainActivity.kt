package com.neonvelocity.game

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.os.Message
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.util.Log
import android.view.WindowManager
import android.widget.Toast
import androidx.core.content.ContextCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import com.google.androidgamesdk.GameActivity

class MainActivity : GameActivity() {

    companion object {
        private const val TAG = "NeonMainActivity"

        private const val AUDIO_FOCUS_GAIN = 0
        private const val AUDIO_FOCUS_LOSS = 1
        private const val AUDIO_FOCUS_LOSS_TRANSIENT = 2
        private const val AUDIO_FOCUS_LOSS_TRANSIENT_CAN_DUCK = 3
        private const val AUDIO_FOCUS_BECOMING_NOISY = 4

        private const val MSG_VIBRATE = 1

        init {
            System.loadLibrary("neonvelocity")
        }
    }

    @Volatile
    private var nativeBridgeReady = false
    @Volatile
    private var hasAudioFocus = false

    private val mainHandler = Handler(Looper.getMainLooper())
    private val audioFocusLock = Any()

    private var audioManager: AudioManager? = null
    private var audioFocusRequest: AudioFocusRequest? = null
    private var becomingNoisyRegistered = false

    private var cachedVibrator: Vibrator? = null
    private var hasAmplitudeControl = false
    private var hapticThread: HandlerThread? = null
    @Volatile
    private var hapticHandler: Handler? = null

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
    private external fun nativeOnAudioFocusChanged(focusEvent: Int)

    private val audioFocusChangeListener = AudioManager.OnAudioFocusChangeListener { focusChange ->
        when (focusChange) {
            AudioManager.AUDIOFOCUS_GAIN -> {
                synchronized(audioFocusLock) {
                    hasAudioFocus = true
                }
                if (::youtubeOverlay.isInitialized) {
                    youtubeOverlay.control("SET_VOLUME:100")
                }
                if (nativeBridgeReady) {
                    nativeOnAudioFocusChanged(AUDIO_FOCUS_GAIN)
                }
            }
            AudioManager.AUDIOFOCUS_LOSS -> {
                synchronized(audioFocusLock) {
                    hasAudioFocus = false
                }
                if (::youtubeOverlay.isInitialized) {
                    youtubeOverlay.pauseForInterruption()
                }
                if (::audioCaptureManager.isInitialized) {
                    audioCaptureManager.notifyPlaybackState(false)
                }
                if (nativeBridgeReady) {
                    nativeOnAudioFocusChanged(AUDIO_FOCUS_LOSS)
                }
            }
            AudioManager.AUDIOFOCUS_LOSS_TRANSIENT -> {
                synchronized(audioFocusLock) {
                    hasAudioFocus = false
                }
                if (::youtubeOverlay.isInitialized) {
                    youtubeOverlay.pauseForInterruption()
                }
                if (::audioCaptureManager.isInitialized) {
                    audioCaptureManager.notifyPlaybackState(false)
                }
                if (nativeBridgeReady) {
                    nativeOnAudioFocusChanged(AUDIO_FOCUS_LOSS_TRANSIENT)
                }
            }
            AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK -> {
                if (::youtubeOverlay.isInitialized) {
                    youtubeOverlay.control("SET_VOLUME:25")
                }
                if (nativeBridgeReady) {
                    nativeOnAudioFocusChanged(AUDIO_FOCUS_LOSS_TRANSIENT_CAN_DUCK)
                }
            }
        }
    }

    private val becomingNoisyReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context?, intent: Intent?) {
            if (intent?.action == AudioManager.ACTION_AUDIO_BECOMING_NOISY) {
                if (::youtubeOverlay.isInitialized) {
                    youtubeOverlay.pauseForInterruption()
                }
                if (::audioCaptureManager.isInitialized) {
                    audioCaptureManager.notifyPlaybackState(false)
                }
                if (nativeBridgeReady) {
                    nativeOnAudioFocusChanged(AUDIO_FOCUS_BECOMING_NOISY)
                }
            }
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            window.attributes = window.attributes.apply {
                layoutInDisplayCutoutMode =
                    WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
            }
        }
        applyImmersiveMode()
        initAudioFocus()
        initHaptics()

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

    override fun onStart() {
        super.onStart()
        registerBecomingNoisyReceiver()
    }

    override fun onResume() {
        super.onResume()
        if (::youtubeOverlay.isInitialized) {
            youtubeOverlay.onResume()
        }
    }

    override fun onPause() {
        if (::audioCaptureManager.isInitialized) {
            audioCaptureManager.notifyPlaybackState(false)
        }
        if (::youtubeOverlay.isInitialized) {
            youtubeOverlay.onPause()
        }
        super.onPause()
    }

    override fun onStop() {
        unregisterBecomingNoisyReceiver()
        abandonAudioFocus()
        super.onStop()
    }

    override fun onDestroy() {
        nativeBridgeReady = false
        unregisterBecomingNoisyReceiver()
        abandonAudioFocus()
        shutdownHaptics()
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

    private fun initAudioFocus() {
        audioManager = getSystemService(Context.AUDIO_SERVICE) as? AudioManager
        val attrs = AudioAttributes.Builder()
            .setUsage(AudioAttributes.USAGE_GAME)
            .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
            .build()
        audioFocusRequest = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
            .setAudioAttributes(attrs)
            .setAcceptsDelayedFocusGain(false)
            .setWillPauseWhenDucked(false)
            .setOnAudioFocusChangeListener(audioFocusChangeListener, mainHandler)
            .build()
    }

    private fun registerBecomingNoisyReceiver() {
        if (becomingNoisyRegistered) return
        try {
            ContextCompat.registerReceiver(
                this,
                becomingNoisyReceiver,
                IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY),
                ContextCompat.RECEIVER_NOT_EXPORTED
            )
            becomingNoisyRegistered = true
        } catch (e: Exception) {
            Log.w(TAG, "Failed to register ACTION_AUDIO_BECOMING_NOISY receiver", e)
        }
    }

    private fun unregisterBecomingNoisyReceiver() {
        if (!becomingNoisyRegistered) return
        becomingNoisyRegistered = false
        try {
            unregisterReceiver(becomingNoisyReceiver)
        } catch (_: IllegalArgumentException) {
        }
    }

    private fun initHaptics() {
        val vibrator: Vibrator? = try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                val vm = getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as? VibratorManager
                vm?.defaultVibrator
            } else {
                @Suppress("DEPRECATION")
                getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
            }
        } catch (_: Throwable) {
            null
        }

        if (vibrator != null) {
            val usable = try {
                vibrator.hasVibrator()
            } catch (_: Throwable) {
                false
            }
            if (usable) {
                cachedVibrator = vibrator
                hasAmplitudeControl = try {
                    vibrator.hasAmplitudeControl()
                } catch (_: Throwable) {
                    false
                }
                val thread = HandlerThread("NeonHaptics").apply { start() }
                hapticThread = thread
                hapticHandler = object : Handler(thread.looper) {
                    override fun handleMessage(msg: Message) {
                        if (msg.what != MSG_VIBRATE) return
                        val durationMs = msg.arg1.toLong().coerceIn(4L, 120L)
                        val amplitude = msg.arg2
                        try {
                            val effect = VibrationEffect.createOneShot(durationMs, amplitude)
                            vibrator.vibrate(effect)
                        } catch (_: Throwable) {
                        }
                    }
                }
            }
        }
    }

    private fun shutdownHaptics() {
        hapticHandler?.removeCallbacksAndMessages(null)
        hapticHandler = null
        hapticThread?.quitSafely()
        hapticThread = null
        cachedVibrator = null
    }

    @Suppress("unused")
    fun requestAudioFocus(): Boolean {
        synchronized(audioFocusLock) {
            if (isFinishing || isDestroyed) {
                hasAudioFocus = false
                return false
            }
            if (hasAudioFocus) {
                return true
            }
            val mgr = audioManager ?: return false
            val req = audioFocusRequest ?: return false
            val granted = try {
                mgr.requestAudioFocus(req) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED
            } catch (_: Exception) {
                false
            }
            hasAudioFocus = granted
            return granted
        }
    }

    @Suppress("unused")
    fun abandonAudioFocus() {
        synchronized(audioFocusLock) {
            hasAudioFocus = false
            val mgr = audioManager ?: return
            val req = audioFocusRequest ?: return
            try {
                mgr.abandonAudioFocusRequest(req)
            } catch (_: Exception) {
            }
        }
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
        abandonAudioFocus()
        runOnUiThread {
            if (!isFinishing && !isDestroyed && ::youtubeOverlay.isInitialized) {
                youtubeOverlay.open(videoIdOrUrl)
            }
        }
    }

    @Suppress("unused")
    fun controlYouTubePlayer(action: String) {
        if (action.equals("PLAY", ignoreCase = true) ||
            action.equals("SHOW_PIP", ignoreCase = true)
        ) {
            abandonAudioFocus()
        }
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
        if (intensity <= 0 || isFinishing || isDestroyed) return
        val handler = hapticHandler ?: return

        val durationMs: Int
        val scaledAmplitude: Int
        when {
            intensity <= 30 -> {
                durationMs = 10
                scaledAmplitude = 36
            }
            intensity < 80 -> {
                // Crisp short tactile click for lane switching
                durationMs = 16
                scaledAmplitude = 96
            }
            intensity < 120 -> {
                // Medium surge for Overdrive activation
                durationMs = 34
                scaledAmplitude = 175
            }
            else -> {
                // Stronger punchy thump for obstacle collision / crash
                durationMs = 65
                scaledAmplitude = 235
            }
        }

        val finalAmplitude = if (hasAmplitudeControl) {
            scaledAmplitude.coerceIn(1, 255)
        } else {
            VibrationEffect.DEFAULT_AMPLITUDE
        }
        handler.obtainMessage(MSG_VIBRATE, durationMs, finalAmplitude).sendToTarget()
    }
}
