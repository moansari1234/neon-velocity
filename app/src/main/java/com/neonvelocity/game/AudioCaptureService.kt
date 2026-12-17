package com.neonvelocity.game

import android.annotation.SuppressLint
import android.app.Activity
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioPlaybackCaptureConfiguration
import android.media.AudioRecord
import android.media.projection.MediaProjection
import android.media.projection.MediaProjectionManager
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.Process
import androidx.annotation.RequiresApi
import androidx.core.app.NotificationCompat

class AudioCaptureService : Service() {

    interface CaptureListener {
        fun onPcmData(samples: ShortArray, sampleCount: Int, sampleRateHz: Int)
        fun onCaptureStarted()
        fun onCaptureStopped(reason: String)
    }

    companion object {
        const val ACTION_START = "com.neonvelocity.game.action.START_CAPTURE"
        const val ACTION_STOP = "com.neonvelocity.game.action.STOP_CAPTURE"
        const val EXTRA_RESULT_CODE = "extra_result_code"
        const val EXTRA_RESULT_DATA = "extra_result_data"
        const val SAMPLE_RATE_HZ = 44100

        private const val CHANNEL_ID = "neon_audio_capture_channel"
        private const val NOTIFICATION_ID = 4102
        private const val PCM_FRAME_SAMPLES = 1024

        @Volatile
        private var captureListener: CaptureListener? = null

        fun setListener(listener: CaptureListener?) {
            captureListener = listener
        }
    }

    private val mainHandler = Handler(Looper.getMainLooper())
    private val stateLock = Any()

    private var mediaProjection: MediaProjection? = null
    private var projectionCallback: MediaProjection.Callback? = null
    private var audioRecord: AudioRecord? = null
    private var captureThread: Thread? = null
    @Volatile
    private var capturing = false
    @Volatile
    private var stopNotified = false

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        when (intent?.action) {
            ACTION_START -> handleStart(intent)
            ACTION_STOP -> stopCaptureInternal("Stopped by user", stopService = true)
            else -> stopSelf()
        }
        return START_NOT_STICKY
    }

    override fun onDestroy() {
        stopCaptureInternal("Service destroyed", stopService = false)
        mainHandler.removeCallbacksAndMessages(null)
        super.onDestroy()
    }

    private fun handleStart(intent: Intent) {
        // Android 14+ requires startForeground() with MEDIA_PROJECTION type BEFORE getMediaProjection().
        createNotificationChannel()
        val notification = buildNotification()
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                startForeground(
                    NOTIFICATION_ID,
                    notification,
                    ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION
                )
            } else {
                startForeground(NOTIFICATION_ID, notification)
            }
        } catch (_: Exception) {
            stopCaptureInternal("Audio capture permission denied — Tap-BPM Sync", stopService = true)
            return
        }

        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
            stopCaptureInternal("Requires Android 10+ — Tap-BPM Sync", stopService = true)
            return
        }

        val resultCode = intent.getIntExtra(EXTRA_RESULT_CODE, Activity.RESULT_CANCELED)
        val resultData: Intent? = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            intent.getParcelableExtra(EXTRA_RESULT_DATA, Intent::class.java)
        } else {
            @Suppress("DEPRECATION")
            intent.getParcelableExtra(EXTRA_RESULT_DATA)
        }

        if (resultCode != Activity.RESULT_OK || resultData == null) {
            stopCaptureInternal("Capture Permission Declined — Tap-BPM Sync", stopService = true)
            return
        }

        stopCaptureInternal("Restarting capture", stopService = false, notify = false)
        synchronized(stateLock) {
            stopNotified = false
        }

        val projectionManager =
            getSystemService(Context.MEDIA_PROJECTION_SERVICE) as? MediaProjectionManager
        val projection = try {
            projectionManager?.getMediaProjection(resultCode, resultData)
        } catch (_: SecurityException) {
            null
        } catch (_: Exception) {
            null
        }

        if (projection == null) {
            stopCaptureInternal("MediaProjection unavailable — Tap-BPM Sync", stopService = true)
            return
        }

        val callback = object : MediaProjection.Callback() {
            override fun onStop() {
                stopCaptureInternal("MediaProjection stopped by system", stopService = true)
            }
        }

        synchronized(stateLock) {
            mediaProjection = projection
            projectionCallback = callback
        }
        // Register MediaProjection.Callback BEFORE starting audio capture (required on Android 14+).
        projection.registerCallback(callback, mainHandler)

        startPlaybackCapture(projection)
    }

    @RequiresApi(Build.VERSION_CODES.Q)
    @SuppressLint("MissingPermission")
    private fun startPlaybackCapture(projection: MediaProjection) {
        val captureConfig = AudioPlaybackCaptureConfiguration.Builder(projection)
            .addMatchingUsage(AudioAttributes.USAGE_MEDIA)
            .build()

        val audioFormat = AudioFormat.Builder()
            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
            .setSampleRate(SAMPLE_RATE_HZ)
            .setChannelMask(AudioFormat.CHANNEL_IN_MONO)
            .build()

        val minBufBytes = AudioRecord.getMinBufferSize(
            SAMPLE_RATE_HZ,
            AudioFormat.CHANNEL_IN_MONO,
            AudioFormat.ENCODING_PCM_16BIT
        )
        val bufferSizeBytes = if (minBufBytes > 0) {
            maxOf(minBufBytes * 2, PCM_FRAME_SAMPLES * 2 * 2)
        } else {
            PCM_FRAME_SAMPLES * 2 * 4
        }

        val record = try {
            AudioRecord.Builder()
                .setAudioFormat(audioFormat)
                .setBufferSizeInBytes(bufferSizeBytes)
                .setAudioPlaybackCaptureConfig(captureConfig)
                .build()
        } catch (_: SecurityException) {
            stopCaptureInternal("Audio capture permission denied — Tap-BPM Sync", stopService = true)
            return
        } catch (_: Exception) {
            stopCaptureInternal("AudioRecord init failed — Tap-BPM Sync", stopService = true)
            return
        }

        if (record.state != AudioRecord.STATE_INITIALIZED) {
            record.release()
            stopCaptureInternal("AudioRecord uninitialized — Tap-BPM Sync", stopService = true)
            return
        }

        synchronized(stateLock) {
            audioRecord = record
            capturing = true
        }

        val thread = Thread({
            Process.setThreadPriority(Process.THREAD_PRIORITY_AUDIO)
            val pcmBuffer = ShortArray(PCM_FRAME_SAMPLES)
            try {
                record.startRecording()
                if (record.recordingState != AudioRecord.RECORDSTATE_RECORDING) {
                    return@Thread
                }
                captureListener?.onCaptureStarted()
                while (capturing) {
                    val readCount = record.read(
                        pcmBuffer,
                        0,
                        pcmBuffer.size,
                        AudioRecord.READ_BLOCKING
                    )
                    if (readCount > 0) {
                        captureListener?.onPcmData(pcmBuffer, readCount, SAMPLE_RATE_HZ)
                    } else if (readCount < 0) {
                        break
                    }
                }
            } catch (_: Exception) {
                // Fall through to clean shutdown
            } finally {
                try {
                    if (record.recordingState == AudioRecord.RECORDSTATE_RECORDING) {
                        record.stop()
                    }
                } catch (_: Exception) {
                }
                try {
                    record.release()
                } catch (_: Exception) {
                }
                synchronized(stateLock) {
                    if (audioRecord === record) {
                        audioRecord = null
                    }
                }
                if (capturing) {
                    stopCaptureInternal("Audio capture ended", stopService = true)
                }
            }
        }, "NeonAudioCapture")

        synchronized(stateLock) {
            captureThread = thread
        }
        thread.start()
    }

    private fun stopCaptureInternal(
        reason: String,
        stopService: Boolean,
        notify: Boolean = true
    ) {
        val threadToJoin: Thread?
        val recordToRelease: AudioRecord?
        val projectionToStop: MediaProjection?
        val callbackToUnregister: MediaProjection.Callback?
        val shouldNotify: Boolean

        synchronized(stateLock) {
            capturing = false
            threadToJoin = captureThread
            captureThread = null
            recordToRelease = audioRecord
            audioRecord = null
            projectionToStop = mediaProjection
            mediaProjection = null
            callbackToUnregister = projectionCallback
            projectionCallback = null
            shouldNotify = notify && !stopNotified
            if (shouldNotify) {
                stopNotified = true
            }
        }

        val calledFromCaptureThread = (threadToJoin != null && Thread.currentThread() === threadToJoin)
        if (!calledFromCaptureThread) {
            try {
                if (recordToRelease?.recordingState == AudioRecord.RECORDSTATE_RECORDING) {
                    recordToRelease.stop()
                }
            } catch (_: Exception) {
            }
        }

        if (threadToJoin != null && !calledFromCaptureThread) {
            try {
                threadToJoin.join(500)
            } catch (_: InterruptedException) {
                Thread.currentThread().interrupt()
            }
        } else if (threadToJoin == null) {
            try {
                recordToRelease?.release()
            } catch (_: Exception) {
            }
        }

        if (projectionToStop != null) {
            if (callbackToUnregister != null) {
                try {
                    projectionToStop.unregisterCallback(callbackToUnregister)
                } catch (_: Exception) {
                }
            }
            try {
                projectionToStop.stop()
            } catch (_: Exception) {
            }
        }

        if (shouldNotify) {
            captureListener?.onCaptureStopped(reason)
        }

        if (stopService) {
            stopForeground(STOP_FOREGROUND_REMOVE)
            stopSelf()
        }
    }

    private fun createNotificationChannel() {
        val manager = getSystemService(Context.NOTIFICATION_SERVICE) as? NotificationManager ?: return
        val existing = manager.getNotificationChannel(CHANNEL_ID)
        if (existing == null) {
            val channel = NotificationChannel(
                CHANNEL_ID,
                "Neon Velocity Audio Sync",
                NotificationManager.IMPORTANCE_LOW
            ).apply {
                description = "Live media audio capture for beat synchronization"
                setShowBadge(false)
            }
            manager.createNotificationChannel(channel)
        }
    }

    private fun buildNotification(): Notification {
        return NotificationCompat.Builder(this, CHANNEL_ID)
            .setContentTitle("NEON VELOCITY")
            .setContentText("Syncing highway beats to live audio")
            .setSmallIcon(android.R.drawable.ic_media_play)
            .setOngoing(true)
            .setSilent(true)
            .setPriority(NotificationCompat.PRIORITY_LOW)
            .build()
    }
}
