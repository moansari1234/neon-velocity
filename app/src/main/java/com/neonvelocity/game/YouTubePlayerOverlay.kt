package com.neonvelocity.game

import android.annotation.SuppressLint
import android.app.Activity
import android.graphics.Color
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.webkit.JavascriptInterface
import android.webkit.WebChromeClient
import android.webkit.WebResourceRequest
import android.webkit.WebSettings
import android.webkit.WebView
import android.webkit.WebViewClient
import android.widget.Button
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import java.util.Locale

class YouTubePlayerOverlay(
    private val activity: Activity,
    private val callback: Callback
) {
    interface Callback {
        fun onYouTubeStateChanged(state: Int, currentTimeSec: Float, durationSec: Float, title: String)
        fun onOverlayVisibilityChanged(visible: Boolean) {}
    }

    companion object {
        const val STATE_HIDDEN = -2
        const val STATE_UNSTARTED = -1
        const val STATE_ENDED = 0
        const val STATE_PLAYING = 1
        const val STATE_PAUSED = 2
        const val STATE_BUFFERING = 3
        const val STATE_CUED = 5

        private const val BASE_URL = "https://www.youtube-nocookie.com"
        private const val DEFAULT_BROWSE_URL = "https://m.youtube.com"
        private const val PIP_SIZE_SMALL_DP = 200
        private const val PIP_SIZE_LARGE_DP = 240
        private const val PIP_MARGIN_DP = 10
        private val VIDEO_ID_REGEX = Regex("^[A-Za-z0-9_-]{11}$")
    }

    private val mainHandler = Handler(Looper.getMainLooper())
    @Volatile
    private var destroyed = false
    @Volatile
    private var overlayVisible = false

    private var pipContainer: LinearLayout? = null
    private var pipWebView: WebView? = null
    private var browseContainer: LinearLayout? = null
    private var browseWebView: WebView? = null

    private var isLargePip = false
    private var isBrowseMode = false
    private var pausedByLifecycle = false
    private var currentVideoId: String? = null
    private var currentState: Int = STATE_HIDDEN
    private var currentTimeSec: Float = 0f
    private var currentDurationSec: Float = 0f
    private var currentTitle: String = ""

    fun open(videoIdOrUrl: String) {
        val trimmed = videoIdOrUrl.trim()
        mainHandler.post {
            if (destroyed) return@post
            val videoId = extractVideoId(trimmed)
            if (videoId != null) {
                showPipPlayer(videoId)
            } else {
                val targetUrl = normalizeBrowseUrl(trimmed)
                showBrowseModal(targetUrl)
            }
        }
    }

    fun control(action: String) {
        val normalized = action.trim()
        mainHandler.post {
            if (destroyed) return@post
            when {
                normalized.equals("PLAY", ignoreCase = true) -> {
                    pausedByLifecycle = false
                    pipWebView?.onResume()
                    pipWebView?.evaluateJavascript("if(window.neonPlay) neonPlay();", null)
                }
                normalized.equals("PAUSE", ignoreCase = true) -> {
                    pipWebView?.evaluateJavascript("if(window.neonPause) neonPause();", null)
                }
                normalized.equals("HIDE", ignoreCase = true) -> {
                    hideAll()
                }
                normalized.equals("SHOW_PIP", ignoreCase = true) -> {
                    val vid = currentVideoId
                    if (vid != null) {
                        showPipPlayer(vid)
                    } else {
                        setOverlayVisibility(false)
                        if (currentState != STATE_HIDDEN) {
                            currentState = STATE_HIDDEN
                            callback.onYouTubeStateChanged(STATE_HIDDEN, currentTimeSec, currentDurationSec, currentTitle)
                        }
                    }
                }
                normalized.equals("BROWSE", ignoreCase = true) -> {
                    showBrowseModal(DEFAULT_BROWSE_URL)
                }
                normalized.equals("TOGGLE_SIZE", ignoreCase = true) -> {
                    isLargePip = !isLargePip
                    applyPipDimensions()
                }
                normalized.startsWith("SEEK:", ignoreCase = true) -> {
                    val sec = normalized.substringAfter(':').toFloatOrNull() ?: return@post
                    val safeSec = sec.coerceAtLeast(0f)
                    pipWebView?.evaluateJavascript("if(window.neonSeek) neonSeek($safeSec);", null)
                }
                normalized.startsWith("SET_VOLUME:", ignoreCase = true) -> {
                    val vol = normalized.substringAfter(':').toIntOrNull()?.coerceIn(0, 100) ?: return@post
                    pipWebView?.evaluateJavascript("if(window.neonSetVolume) neonSetVolume($vol);", null)
                }
            }
        }
    }

    fun isVisible(): Boolean = overlayVisible

    fun pauseForInterruption() {
        runOnMain {
            if (destroyed) return@runOnMain
            pausePlayerInternal(pauseWebViews = false)
        }
    }

    fun onPause() {
        runOnMain {
            if (destroyed) return@runOnMain
            pausedByLifecycle = true
            pausePlayerInternal(pauseWebViews = true)
        }
    }

    fun onResume() {
        runOnMain {
            if (destroyed || activity.isFinishing || activity.isDestroyed) return@runOnMain
            val pipVisible = !isBrowseMode &&
                pipContainer?.visibility == View.VISIBLE &&
                currentState != STATE_HIDDEN
            val browseVisible = isBrowseMode &&
                browseContainer?.visibility == View.VISIBLE

            if (pipVisible) {
                pipWebView?.onResume()
                if (pausedByLifecycle) {
                    pipWebView?.evaluateJavascript("if(window.neonPause) neonPause();", null)
                }
            } else {
                pipWebView?.onPause()
            }

            if (browseVisible) {
                browseWebView?.onResume()
            } else {
                browseWebView?.onPause()
            }
            pausedByLifecycle = false
        }
    }

    private inline fun runOnMain(crossinline block: () -> Unit) {
        if (Looper.myLooper() == Looper.getMainLooper()) {
            block()
        } else {
            mainHandler.post { block() }
        }
    }

    private fun pausePlayerInternal(pauseWebViews: Boolean) {
        if (pipWebView != null && currentState != STATE_HIDDEN) {
            pipWebView?.evaluateJavascript("if(window.neonPause) neonPause();", null)
        }
        if (currentState == STATE_PLAYING || currentState == STATE_BUFFERING) {
            currentState = STATE_PAUSED
            callback.onYouTubeStateChanged(STATE_PAUSED, currentTimeSec, currentDurationSec, currentTitle)
        }
        if (pauseWebViews) {
            pipWebView?.onPause()
            browseWebView?.onPause()
        }
    }

    fun destroy() {
        destroyed = true
        overlayVisible = false
        mainHandler.removeCallbacksAndMessages(null)
        val detachAndDestroy = Runnable {
            pipContainer?.let { (it.parent as? ViewGroup)?.removeView(it) }
            browseContainer?.let { (it.parent as? ViewGroup)?.removeView(it) }
            pipWebView?.apply {
                stopLoading()
                removeJavascriptInterface("NeonYT")
                destroy()
            }
            browseWebView?.apply {
                stopLoading()
                destroy()
            }
            pipContainer = null
            pipWebView = null
            browseContainer = null
            browseWebView = null
        }
        if (Looper.myLooper() == Looper.getMainLooper()) {
            detachAndDestroy.run()
        } else {
            mainHandler.post(detachAndDestroy)
        }
    }

    private fun showPipPlayer(videoId: String) {
        if (destroyed || activity.isFinishing || activity.isDestroyed) return
        isBrowseMode = false
        pausedByLifecycle = false
        browseWebView?.onPause()
        browseContainer?.visibility = View.GONE

        ensurePipViews()
        pipContainer?.visibility = View.VISIBLE
        pipWebView?.onResume()
        setOverlayVisibility(true)

        if (currentVideoId != videoId || currentState == STATE_HIDDEN) {
            currentVideoId = videoId
            currentTimeSec = 0f
            currentDurationSec = 0f
            currentTitle = ""
            currentState = STATE_UNSTARTED
            val html = buildIFrameHtml(videoId)
            pipWebView?.loadDataWithBaseURL(BASE_URL, html, "text/html", "utf-8", null)
        }
    }

    private fun showBrowseModal(url: String) {
        if (destroyed || activity.isFinishing || activity.isDestroyed) return
        isBrowseMode = true
        pipWebView?.evaluateJavascript("if(window.neonPause) neonPause();", null)
        pipWebView?.onPause()
        pipContainer?.visibility = View.GONE

        ensureBrowseViews()
        browseContainer?.visibility = View.VISIBLE
        browseWebView?.onResume()
        browseWebView?.loadUrl(url)
        setOverlayVisibility(true)
    }

    private fun hideAll() {
        isBrowseMode = false
        pausedByLifecycle = false
        pipWebView?.evaluateJavascript("if(window.neonPause) neonPause();", null)
        pipWebView?.onPause()
        browseWebView?.onPause()
        pipContainer?.visibility = View.GONE
        browseContainer?.visibility = View.GONE
        currentState = STATE_HIDDEN
        setOverlayVisibility(false)
        callback.onYouTubeStateChanged(STATE_HIDDEN, currentTimeSec, currentDurationSec, currentTitle)
    }

    private fun setOverlayVisibility(visible: Boolean) {
        if (overlayVisible != visible) {
            overlayVisible = visible
            callback.onOverlayVisibilityChanged(visible)
        }
    }

    @SuppressLint("SetJavaScriptEnabled")
    private fun ensurePipViews() {
        if (pipContainer != null) return
        val contentRoot = activity.findViewById<ViewGroup>(android.R.id.content) ?: return

        val container = LinearLayout(activity).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(Color.parseColor("#E60A0B18"))
            visibility = View.GONE
        }

        val webView = WebView(activity).apply {
            configureWebViewSettings(settings)
            webChromeClient = WebChromeClient()
            webViewClient = object : WebViewClient() {
                override fun shouldOverrideUrlLoading(
                    view: WebView?,
                    request: WebResourceRequest?
                ): Boolean {
                    if (request?.isForMainFrame != true) return false
                    val urlStr = request.url?.toString() ?: return false
                    val clickedId = extractVideoId(urlStr)
                    if (clickedId != null && clickedId != currentVideoId) {
                        showPipPlayer(clickedId)
                    }
                    return true
                }
            }
            addJavascriptInterface(YouTubeJsBridge(), "NeonYT")
        }

        // Control strip placed strictly OUTSIDE the >=200x200dp WebView so zero views overlap video.
        val controlBar = LinearLayout(activity).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL or Gravity.END
            setBackgroundColor(Color.parseColor("#FF101326"))
            setPadding(dp(4), dp(2), dp(4), dp(2))
        }

        val sizeBtn = createStripButton("SIZE") { control("TOGGLE_SIZE") }
        val browseBtn = createStripButton("BROWSE") { control("BROWSE") }
        val closeBtn = createStripButton("HIDE") { control("HIDE") }
        controlBar.addView(sizeBtn)
        controlBar.addView(browseBtn)
        controlBar.addView(closeBtn)

        val sizePx = dp(if (isLargePip) PIP_SIZE_LARGE_DP else PIP_SIZE_SMALL_DP)
        container.addView(webView, LinearLayout.LayoutParams(sizePx, sizePx))
        container.addView(
            controlBar,
            LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                dp(28)
            )
        )

        val rootParams = FrameLayout.LayoutParams(
            FrameLayout.LayoutParams.WRAP_CONTENT,
            FrameLayout.LayoutParams.WRAP_CONTENT,
            Gravity.TOP or Gravity.END
        ).apply {
            val margin = dp(PIP_MARGIN_DP)
            setMargins(margin, margin, margin, margin)
        }

        contentRoot.addView(container, rootParams)
        pipContainer = container
        pipWebView = webView
    }

    @SuppressLint("SetJavaScriptEnabled")
    private fun ensureBrowseViews() {
        if (browseContainer != null) return
        val contentRoot = activity.findViewById<ViewGroup>(android.R.id.content) ?: return

        val container = LinearLayout(activity).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(Color.parseColor("#F20A0B18"))
            visibility = View.GONE
        }

        val headerBar = LinearLayout(activity).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setBackgroundColor(Color.parseColor("#FF141830"))
            setPadding(dp(12), dp(6), dp(12), dp(6))
        }

        val titleLabel = TextView(activity).apply {
            text = "NEON VELOCITY // BROWSE YOUTUBE"
            setTextColor(Color.parseColor("#FF00F0FF"))
            textSize = 13f
            layoutParams = LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f)
        }

        val dockBtn = createHeaderButton("DOCK VIDEO PiP", "#FF00F0FF") {
            browseWebView?.evaluateJavascript("window.location.href") { rawUrl ->
                val cleanUrl = rawUrl?.trim('"') ?: browseWebView?.url.orEmpty()
                val vid = extractVideoId(cleanUrl) ?: extractVideoId(browseWebView?.url.orEmpty())
                if (vid != null) {
                    showPipPlayer(vid)
                }
            }
        }
        val closeBtn = createHeaderButton("CLOSE", "#FFFF007F") {
            hideAll()
        }

        headerBar.addView(titleLabel)
        headerBar.addView(dockBtn)
        headerBar.addView(closeBtn)

        val webView = WebView(activity).apply {
            configureWebViewSettings(settings)
            webChromeClient = WebChromeClient()
            webViewClient = object : WebViewClient() {
                override fun shouldOverrideUrlLoading(
                    view: WebView?,
                    request: WebResourceRequest?
                ): Boolean {
                    val urlStr = request?.url?.toString() ?: return false
                    val vid = extractVideoId(urlStr)
                    if (vid != null) {
                        showPipPlayer(vid)
                        return true
                    }
                    return false
                }

                override fun doUpdateVisitedHistory(view: WebView?, url: String?, isReload: Boolean) {
                    super.doUpdateVisitedHistory(view, url, isReload)
                    if (!isBrowseMode || url.isNullOrBlank()) return
                    val vid = extractVideoId(url)
                    if (vid != null) {
                        showPipPlayer(vid)
                    }
                }
            }
        }

        container.addView(
            headerBar,
            LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                dp(44)
            )
        )
        container.addView(
            webView,
            LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                0,
                1f
            )
        )

        val metrics = activity.resources.displayMetrics
        val modalWidth = (metrics.widthPixels * 0.86f).toInt().coerceAtLeast(dp(320))
        val modalHeight = (metrics.heightPixels * 0.84f).toInt().coerceAtLeast(dp(240))
        val rootParams = FrameLayout.LayoutParams(
            modalWidth,
            modalHeight,
            Gravity.CENTER
        )

        contentRoot.addView(container, rootParams)
        browseContainer = container
        browseWebView = webView
    }

    private fun applyPipDimensions() {
        val webView = pipWebView ?: return
        val sizePx = dp(if (isLargePip) PIP_SIZE_LARGE_DP else PIP_SIZE_SMALL_DP)
        val params = webView.layoutParams ?: return
        params.width = sizePx
        params.height = sizePx
        webView.layoutParams = params
    }

    @SuppressLint("SetJavaScriptEnabled")
    private fun configureWebViewSettings(settings: WebSettings) {
        settings.javaScriptEnabled = true
        settings.domStorageEnabled = true
        settings.mediaPlaybackRequiresUserGesture = false
        settings.loadsImagesAutomatically = true
        settings.mixedContentMode = WebSettings.MIXED_CONTENT_COMPATIBILITY_MODE
        settings.useWideViewPort = true
        settings.loadWithOverviewMode = true
    }

    private fun createStripButton(label: String, onClick: () -> Unit): Button {
        return Button(activity).apply {
            text = label
            textSize = 10f
            setTextColor(Color.WHITE)
            setBackgroundColor(Color.TRANSPARENT)
            minHeight = 0
            minWidth = 0
            setPadding(dp(6), dp(2), dp(6), dp(2))
            setOnClickListener { onClick() }
        }
    }

    private fun createHeaderButton(label: String, hexColor: String, onClick: () -> Unit): Button {
        return Button(activity).apply {
            text = label
            textSize = 11f
            setTextColor(Color.parseColor(hexColor))
            setBackgroundColor(Color.parseColor("#FF1F2447"))
            minHeight = 0
            setPadding(dp(10), dp(4), dp(10), dp(4))
            layoutParams = LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT,
                LinearLayout.LayoutParams.WRAP_CONTENT
            ).apply {
                marginStart = dp(8)
            }
            setOnClickListener { onClick() }
        }
    }

    private fun dp(value: Int): Int {
        return TypedValue.applyDimension(
            TypedValue.COMPLEX_UNIT_DIP,
            value.toFloat(),
            activity.resources.displayMetrics
        ).toInt()
    }

    private fun normalizeBrowseUrl(input: String): String {
        if (input.isBlank()) return DEFAULT_BROWSE_URL
        val lower = input.lowercase(Locale.ROOT)
        return when {
            lower.startsWith("http://") || lower.startsWith("https://") -> input
            lower.contains("youtube.com") || lower.contains("youtu.be") -> "https://$input"
            else -> DEFAULT_BROWSE_URL
        }
    }

    private fun extractVideoId(input: String): String? {
        if (input.isBlank()) return null
        if (VIDEO_ID_REGEX.matches(input)) return input

        val normalized = if (input.startsWith("http://", ignoreCase = true) ||
            input.startsWith("https://", ignoreCase = true)
        ) {
            input
        } else {
            "https://$input"
        }

        val uri = try {
            Uri.parse(normalized)
        } catch (_: Exception) {
            return null
        }

        val host = uri.host?.lowercase(Locale.ROOT) ?: return null
        if (host == "youtu.be" || host.endsWith(".youtu.be")) {
            val candidate = uri.pathSegments.firstOrNull()
            return candidate?.takeIf { VIDEO_ID_REGEX.matches(it) }
        }

        if (host == "youtube.com" || host.endsWith(".youtube.com") ||
            host == "youtube-nocookie.com" || host.endsWith(".youtube-nocookie.com")
        ) {
            val vParam = uri.getQueryParameter("v")
            if (vParam != null && VIDEO_ID_REGEX.matches(vParam)) {
                return vParam
            }
            val segments = uri.pathSegments
            if (segments.size >= 2) {
                val prefix = segments[0].lowercase(Locale.ROOT)
                if (prefix == "shorts" || prefix == "embed" || prefix == "live" || prefix == "v") {
                    val candidate = segments[1]
                    if (VIDEO_ID_REGEX.matches(candidate)) {
                        return candidate
                    }
                }
            }
        }
        return null
    }

    private fun buildIFrameHtml(videoId: String): String {
        val safeId = videoId.replace(Regex("[^A-Za-z0-9_-]"), "")
        return """
            <!DOCTYPE html>
            <html>
            <head>
              <meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no">
              <style>
                html, body {
                  margin: 0;
                  padding: 0;
                  width: 100%;
                  height: 100%;
                  background: #000;
                  overflow: hidden;
                }
                #player {
                  width: 100%;
                  height: 100%;
                }
              </style>
            </head>
            <body>
              <div id="player"></div>
              <script src="https://www.youtube.com/iframe_api"></script>
              <script>
                var player = null;
                var pollTimer = null;

                function startPolling() {
                  if (pollTimer !== null) return;
                  pollTimer = setInterval(function() {
                    if (player && typeof player.getCurrentTime === 'function') {
                      try {
                        var t = player.getCurrentTime() || 0;
                        NeonYT.onCurrentTime(t);
                      } catch (e) {}
                    }
                  }, 55);
                }

                function stopPolling() {
                  if (pollTimer !== null) {
                    clearInterval(pollTimer);
                    pollTimer = null;
                  }
                }

                function onYouTubeIframeAPIReady() {
                  player = new YT.Player('player', {
                    width: '100%',
                    height: '100%',
                    videoId: '$safeId',
                    host: 'https://www.youtube-nocookie.com',
                    playerVars: {
                      origin: 'https://www.youtube-nocookie.com',
                      enablejsapi: 1,
                      playsinline: 1,
                      rel: 0,
                      modestbranding: 1,
                      autoplay: 1
                    },
                    events: {
                      onReady: function(event) {
                        var dur = 0;
                        var title = '';
                        try {
                          dur = event.target.getDuration() || 0;
                          var data = event.target.getVideoData ? event.target.getVideoData() : null;
                          if (data && data.title) title = data.title;
                        } catch (e) {}
                        NeonYT.onPlayerReady(dur, title);
                      },
                      onStateChange: function(event) {
                        var state = event.data;
                        NeonYT.onStateChange(state);
                        if (state === 1) {
                          startPolling();
                          try {
                            var dur = player.getDuration() || 0;
                            if (dur > 0) NeonYT.onDuration(dur);
                            var data = player.getVideoData ? player.getVideoData() : null;
                            if (data && data.title) NeonYT.onTitle(data.title);
                          } catch (e) {}
                        } else {
                          stopPolling();
                        }
                      },
                      onError: function(event) {
                        stopPolling();
                        NeonYT.onPlayerError(event.data || -1);
                      }
                    }
                  });
                }

                window.neonPlay = function() {
                  if (player && typeof player.playVideo === 'function') player.playVideo();
                };
                window.neonPause = function() {
                  stopPolling();
                  if (player && typeof player.pauseVideo === 'function') player.pauseVideo();
                };
                window.neonSeek = function(sec) {
                  if (player && typeof player.seekTo === 'function') player.seekTo(sec, true);
                };
                window.neonSetVolume = function(vol) {
                  if (player && typeof player.setVolume === 'function') player.setVolume(vol);
                };
              </script>
            </body>
            </html>
        """.trimIndent()
    }

    private inner class YouTubeJsBridge {
        @JavascriptInterface
        fun onPlayerReady(durationSec: Float, title: String) {
            mainHandler.post {
                if (destroyed) return@post
                if (durationSec > 0f) currentDurationSec = durationSec
                if (title.isNotBlank()) currentTitle = title
                if (currentState == STATE_HIDDEN) currentState = STATE_CUED
                callback.onYouTubeStateChanged(currentState, currentTimeSec, currentDurationSec, currentTitle)
            }
        }

        @JavascriptInterface
        fun onStateChange(state: Int) {
            mainHandler.post {
                if (destroyed) return@post
                if (currentState == STATE_HIDDEN && state != STATE_PLAYING) return@post
                if (state == STATE_PLAYING) {
                    pausedByLifecycle = false
                }
                currentState = state
                callback.onYouTubeStateChanged(currentState, currentTimeSec, currentDurationSec, currentTitle)
            }
        }

        @JavascriptInterface
        fun onDuration(durationSec: Float) {
            mainHandler.post {
                if (destroyed || currentState == STATE_HIDDEN) return@post
                if (durationSec > 0f && durationSec.isFinite()) {
                    currentDurationSec = durationSec
                    callback.onYouTubeStateChanged(currentState, currentTimeSec, currentDurationSec, currentTitle)
                }
            }
        }

        @JavascriptInterface
        fun onCurrentTime(timeSec: Float) {
            mainHandler.post {
                if (destroyed || currentState != STATE_PLAYING || !timeSec.isFinite()) return@post
                currentTimeSec = timeSec.coerceAtLeast(0f)
                callback.onYouTubeStateChanged(currentState, currentTimeSec, currentDurationSec, currentTitle)
            }
        }

        @JavascriptInterface
        fun onTitle(title: String) {
            mainHandler.post {
                if (destroyed || currentState == STATE_HIDDEN) return@post
                if (title.isNotBlank()) {
                    currentTitle = title
                    callback.onYouTubeStateChanged(currentState, currentTimeSec, currentDurationSec, currentTitle)
                }
            }
        }

        @JavascriptInterface
        fun onPlayerError(code: Int) {
            mainHandler.post {
                if (destroyed) return@post
                currentState = STATE_UNSTARTED
                callback.onYouTubeStateChanged(STATE_UNSTARTED, currentTimeSec, currentDurationSec, "YouTube Error ($code)")
            }
        }
    }
}
