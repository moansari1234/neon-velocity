package com.neonvelocity.game

import android.app.Activity
import android.content.ActivityNotFoundException
import android.content.Intent
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.os.ParcelFileDescriptor
import android.provider.OpenableColumns
import androidx.activity.ComponentActivity
import androidx.activity.result.ActivityResultLauncher
import androidx.activity.result.contract.ActivityResultContracts
import java.io.File
import java.io.FileOutputStream
import java.security.MessageDigest
import java.util.Locale
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors

class LocalAudioPicker(
    private val activity: ComponentActivity,
    private val onAudioSelected: (filePath: String, displayName: String) -> Unit,
    private val onSelectionFailed: (reason: String) -> Unit = {}
) {
    companion object {
        private const val MAX_AUDIO_BYTES = 256L * 1024L * 1024L
        private const val IO_BUFFER_SIZE = 32 * 1024
        private const val HEADER_PEEK_BYTES = 12
        private const val LOCAL_AUDIO_DIR = "local_audio"

        private val SUPPORTED_MIME_TYPES = arrayOf(
            "audio/mpeg",
            "audio/mp3",
            "audio/wav",
            "audio/x-wav",
            "audio/wave",
            "audio/ogg",
            "application/ogg",
            "audio/vorbis"
        )
    }

    private val mainHandler = Handler(Looper.getMainLooper())
    private val executor: ExecutorService = Executors.newSingleThreadExecutor { runnable ->
        Thread(runnable, "NeonLocalAudioPicker").apply { isDaemon = true }
    }
    private var launcher: ActivityResultLauncher<Intent>? = null
    @Volatile
    private var isShutdown = false

    fun register() {
        launcher = activity.registerForActivityResult(
            ActivityResultContracts.StartActivityForResult()
        ) { result ->
            if (isShutdown) return@registerForActivityResult
            if (result.resultCode != Activity.RESULT_OK) {
                if (result.resultCode != Activity.RESULT_CANCELED) {
                    onSelectionFailed("Audio selection failed")
                }
                return@registerForActivityResult
            }
            val uri = result.data?.data
            if (uri == null) {
                onSelectionFailed("No audio file returned")
                return@registerForActivityResult
            }
            importUriAsync(uri)
        }
    }

    fun launch() {
        val currentLauncher = launcher
        if (currentLauncher == null) {
            onSelectionFailed("LocalAudioPicker.register() must be called before launch()")
            return
        }
        val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "audio/*"
            putExtra(Intent.EXTRA_MIME_TYPES, SUPPORTED_MIME_TYPES)
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
        try {
            currentLauncher.launch(intent)
        } catch (_: ActivityNotFoundException) {
            onSelectionFailed("No document picker available on this device")
        }
    }

    fun openReadOnlyFd(uri: Uri): ParcelFileDescriptor? {
        return try {
            activity.contentResolver.openFileDescriptor(uri, "r")
        } catch (_: Exception) {
            null
        }
    }

    fun shutdown() {
        isShutdown = true
        executor.shutdownNow()
        mainHandler.removeCallbacksAndMessages(null)
    }

    private fun importUriAsync(uri: Uri) {
        if (isShutdown) return
        executor.execute {
            if (isShutdown) return@execute
            try {
                val displayName = queryDisplayName(uri)
                val mimeType = activity.contentResolver.getType(uri)
                val audioDir = File(activity.filesDir, LOCAL_AUDIO_DIR)
                if (!audioDir.exists() && !audioDir.mkdirs()) {
                    postFailure("Failed to create local audio directory")
                    return@execute
                }

                val inputStream = activity.contentResolver.openInputStream(uri)
                if (inputStream == null) {
                    postFailure("Unable to open selected audio file")
                    return@execute
                }

                var tempFile: File? = null
                try {
                    val header = ByteArray(HEADER_PEEK_BYTES)
                    var headerRead = 0
                    inputStream.use { stream ->
                        while (headerRead < HEADER_PEEK_BYTES) {
                            val n = stream.read(header, headerRead, HEADER_PEEK_BYTES - headerRead)
                            if (n <= 0) break
                            headerRead += n
                        }
                        if (headerRead == 0) {
                            postFailure("Selected audio file is empty")
                            return@execute
                        }

                        val ext = resolveExtension(header, headerRead, mimeType, displayName)
                        if (ext == null) {
                            postFailure("Unsupported audio format (use MP3, WAV, or OGG)")
                            return@execute
                        }

                        val safeName = sanitizeBaseName(displayName)
                        val stagingPrefix = "staging_${System.nanoTime()}_$safeName"
                        tempFile = File(audioDir, "$stagingPrefix.$ext.tmp")
                        val digest = MessageDigest.getInstance("SHA-256")
                        var totalBytes = 0L

                        FileOutputStream(tempFile).use { out ->
                            out.write(header, 0, headerRead)
                            digest.update(header, 0, headerRead)
                            totalBytes += headerRead

                            val buffer = ByteArray(IO_BUFFER_SIZE)
                            while (true) {
                                if (isShutdown) return@execute
                                val bytesRead = stream.read(buffer)
                                if (bytesRead < 0) break
                                totalBytes += bytesRead
                                if (totalBytes > MAX_AUDIO_BYTES) {
                                    postFailure("Audio file exceeds 256 MiB limit")
                                    return@execute
                                }
                                out.write(buffer, 0, bytesRead)
                                digest.update(buffer, 0, bytesRead)
                            }
                            out.fd.sync()
                        }

                        val hashHex = digest.digest().joinToString("") { "%02x".format(it) }.take(16)
                        val destFile = File(audioDir, "${hashHex}_${safeName}.$ext")
                        if (destFile.exists() && destFile.length() == totalBytes) {
                            tempFile?.delete()
                        } else {
                            if (destFile.exists()) {
                                destFile.delete()
                            }
                            val renamed = tempFile?.renameTo(destFile) == true
                            if (!renamed) {
                                postFailure("Failed to finalize imported audio file")
                                return@execute
                            }
                        }

                        if (!isShutdown) {
                            mainHandler.post {
                                if (!isShutdown) {
                                    onAudioSelected(destFile.absolutePath, displayName)
                                }
                            }
                        }
                    }
                } finally {
                    if (tempFile != null && tempFile!!.exists()) {
                        tempFile!!.delete()
                    }
                }
            } catch (e: Exception) {
                postFailure(e.message ?: "Failed to import local audio")
            }
        }
    }

    private fun queryDisplayName(uri: Uri): String {
        val projection = arrayOf(OpenableColumns.DISPLAY_NAME)
        try {
            activity.contentResolver.query(uri, projection, null, null, null)?.use { cursor ->
                if (cursor.moveToFirst()) {
                    val idx = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                    if (idx >= 0) {
                        val name = cursor.getString(idx)
                        if (!name.isNullOrBlank()) return name
                    }
                }
            }
        } catch (_: Exception) {
            // Fall through to URI segment fallback
        }
        return uri.lastPathSegment?.substringAfterLast('/')?.takeIf { it.isNotBlank() }
            ?: "local_track"
    }

    private fun resolveExtension(
        header: ByteArray,
        headerLen: Int,
        mimeType: String?,
        displayName: String
    ): String? {
        detectExtensionFromHeader(header, headerLen)?.let { return it }
        detectExtensionFromMime(mimeType)?.let { return it }
        detectExtensionFromName(displayName)?.let { return it }
        return null
    }

    private fun detectExtensionFromHeader(header: ByteArray, len: Int): String? {
        if (len >= 12 &&
            header[0] == 'R'.code.toByte() &&
            header[1] == 'I'.code.toByte() &&
            header[2] == 'F'.code.toByte() &&
            header[3] == 'F'.code.toByte() &&
            header[8] == 'W'.code.toByte() &&
            header[9] == 'A'.code.toByte() &&
            header[10] == 'V'.code.toByte() &&
            header[11] == 'E'.code.toByte()
        ) {
            return "wav"
        }
        if (len >= 4 &&
            header[0] == 'O'.code.toByte() &&
            header[1] == 'g'.code.toByte() &&
            header[2] == 'g'.code.toByte() &&
            header[3] == 'S'.code.toByte()
        ) {
            return "ogg"
        }
        if (len >= 3 &&
            header[0] == 'I'.code.toByte() &&
            header[1] == 'D'.code.toByte() &&
            header[2] == '3'.code.toByte()
        ) {
            return "mp3"
        }
        if (len >= 2) {
            val b0 = header[0].toInt() and 0xFF
            val b1 = header[1].toInt() and 0xFF
            if (b0 == 0xFF && (b1 and 0xE0) == 0xE0) {
                return "mp3"
            }
        }
        return null
    }

    private fun detectExtensionFromMime(mimeType: String?): String? {
        val normalized = mimeType?.lowercase(Locale.ROOT)?.substringBefore(';')?.trim() ?: return null
        return when (normalized) {
            "audio/mpeg", "audio/mp3" -> "mp3"
            "audio/wav", "audio/x-wav", "audio/wave", "audio/vnd.wave" -> "wav"
            "audio/ogg", "application/ogg", "audio/vorbis" -> "ogg"
            else -> null
        }
    }

    private fun detectExtensionFromName(displayName: String): String? {
        val ext = displayName.substringAfterLast('.', "").lowercase(Locale.ROOT)
        return when (ext) {
            "mp3", "wav", "ogg" -> ext
            else -> null
        }
    }

    private fun sanitizeBaseName(displayName: String): String {
        val base = displayName.substringBeforeLast('.', displayName)
        val sanitized = base.replace(Regex("[^a-zA-Z0-9_-]"), "_").trim('_')
        return if (sanitized.isEmpty()) "track" else sanitized.take(40)
    }

    private fun postFailure(reason: String) {
        if (isShutdown) return
        mainHandler.post {
            if (!isShutdown) {
                onSelectionFailed(reason)
            }
        }
    }
}
