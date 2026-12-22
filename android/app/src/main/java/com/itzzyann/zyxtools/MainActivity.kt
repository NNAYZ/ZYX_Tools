package com.itzzyann.zyxtools

import android.annotation.SuppressLint
import android.app.DownloadManager
import android.content.ContentValues
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.provider.MediaStore
import android.webkit.JavascriptInterface
import android.webkit.WebChromeClient
import android.webkit.WebResourceRequest
import android.webkit.WebSettings
import android.webkit.WebView
import android.webkit.WebViewClient
import androidx.appcompat.app.AppCompatActivity
import androidx.lifecycle.lifecycleScope
import com.yausername.ffmpeg.FFmpeg
import com.yausername.youtubedl_android.YoutubeDL
import com.yausername.youtubedl_android.YoutubeDLRequest
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.io.File
import java.io.FileInputStream
import java.util.Locale
import java.util.UUID
import java.util.concurrent.atomic.AtomicReference

class MainActivity : AppCompatActivity() {

    private lateinit var webView: WebView

    // Work dir (always writable). Final files are exported to public Downloads/ZYXTools.
    private val workDir: File by lazy {
        File(getExternalFilesDir(Environment.DIRECTORY_DOWNLOADS), "work").also {
            if (!it.exists()) it.mkdirs()
        }
    }

    private val publicDirLabel: String = "Downloads/ZYXTools"

    // Tried in order when YouTube returns 403 / Forbidden on Android.
    private val playerClients = listOf("", "android_vr", "tv", "mweb")

    private val currentProcessId = AtomicReference<String?>(null)
    @Volatile private var lastDownloadedFile: File? = null

    @SuppressLint("SetJavaScriptEnabled")
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        webView = WebView(this)
        setContentView(webView)

        val settings = webView.settings
        settings.javaScriptEnabled = true
        settings.domStorageEnabled = true
        settings.allowFileAccess = true
        settings.allowContentAccess = true
        settings.mixedContentMode = WebSettings.MIXED_CONTENT_NEVER_ALLOW

        webView.webChromeClient = WebChromeClient()
        webView.webViewClient = object : WebViewClient() {
            override fun shouldOverrideUrlLoading(view: WebView, request: WebResourceRequest): Boolean {
                val uri = request.url
                return if (uri.scheme == "file") false else {
                    startActivity(Intent(Intent.ACTION_VIEW, uri))
                    true
                }
            }
        }

        webView.addJavascriptInterface(Bridge(), "ZYX")
        webView.loadUrl("file:///android_asset/ui/index.html")
    }

    override fun onDestroy() {
        cancelDownload()
        webView.destroy()
        super.onDestroy()
    }

    private fun send(vararg parts: String) {
        val msg = parts.joinToString("\t") { it.replace("\t", " ").replace("\n", " ") }
        val js = "window.__zyx_fromNative(" + JSONObject.quote(msg) + ")"
        runOnUiThread {
            if (::webView.isInitialized) webView.evaluateJavascript(js, null)
        }
    }

    private fun emitToolsState() {
        // youtubedl-android is initialized in App.onCreate; report ready.
        val ready = try {
            YoutubeDL.getInstance().versionName(this)
            true
        } catch (_: Throwable) {
            false
        }
        send("tools", if (ready) "1" else "0")
    }

    private fun tidy(text: String?): String {
        if (text == null) return ""
        return text.replace('\t', ' ').replace('\r', ' ').replace('\n', ' ').trim()
    }

    private fun looksLikeUrl(url: String): Boolean {
        if (url.length > 2000) return false
        if (!url.startsWith("https://") && !url.startsWith("http://")) return false
        return !url.any { it.isWhitespace() }
    }

    private fun oneOf(value: String, allowed: Set<String>): Boolean = allowed.contains(value)

    private fun isBlockedError(text: String?): Boolean {
        if (text == null) return false
        val lower = text.lowercase(Locale.US)
        return lower.contains("403") ||
               lower.contains("forbidden") ||
               lower.contains("unable to download video data") ||
               lower.contains("sign in to confirm")
    }

    private fun friendlyError(raw: String?, fallback: String): String {
        val first = tidy(raw?.lineSequence()?.firstOrNull())
        if (first.isBlank()) return fallback
        return if (isBlockedError(first))
            "YouTube blocked this download (HTTP 403). Try again later or switch format."
        else first
    }

    private fun infoRequest(url: String, client: String): YoutubeDLRequest {
        val request = YoutubeDLRequest(url)
        request.addOption("--no-playlist")
        request.addOption("--retries", "2")
        if (client.isNotEmpty()) {
            request.addOption("--extractor-args", "youtube:player_client=$client")
        }
        return request
    }

    private fun requestInfo(url: String) {
        if (!looksLikeUrl(url)) {
            send("info", "error", "That does not look like a valid link.")
            return
        }

        lifecycleScope.launch {
            var lastError = "Could not read that link."
            for ((index, client) in playerClients.withIndex()) {
                try {
                    val info = withContext(Dispatchers.IO) {
                        YoutubeDL.getInstance().getInfo(infoRequest(url, client))
                    }

                    val title = tidy(info.title ?: "Unknown title")
                    val uploader = tidy(info.uploader ?: "NA")
                    val duration = (info.duration ?: 0).toString()
                    val thumb = tidy(info.thumbnail ?: "")
                    send("info", "ok", title, uploader, duration, thumb)
                    return@launch
                } catch (e: Exception) {
                    lastError = e.message ?: lastError
                    if (!isBlockedError(lastError) || index == playerClients.lastIndex) break
                }
            }
            send("info", "error", friendlyError(lastError, "Could not read that link."))
        }
    }

    private fun requestCredits() {
        lifecycleScope.launch {
            val ytdlp = withContext(Dispatchers.IO) {
                try {
                    tidy(YoutubeDL.getInstance().versionName(applicationContext) ?: "unknown")
                } catch (_: Throwable) {
                    try { tidy(YoutubeDL.getInstance().version(applicationContext) ?: "unknown") }
                    catch (_: Throwable) { "unknown" }
                }
            }
            val ffmpeg = withContext(Dispatchers.IO) {
                try {
                    // Some versions expose FFmpeg.getInstance().version(context); fall back gracefully.
                    val method = FFmpeg.getInstance().javaClass.methods.firstOrNull { it.name == "version" }
                    val v = method?.invoke(FFmpeg.getInstance(), applicationContext) as? String
                    if (v.isNullOrBlank()) "bundled" else tidy(v)
                } catch (_: Throwable) {
                    "bundled"
                }
            }
            send("credits", "yt-dlp|$ytdlp", "ffmpeg|$ffmpeg")
        }
    }

    private fun downloadRequest(parts: List<String>, client: String): YoutubeDLRequest? {
        val url = parts[1]
        val mode = parts[2]

        val request = YoutubeDLRequest(url)
        request.addOption("--no-playlist")
        request.addOption("--no-warnings")
        request.addOption("--newline")
        request.addOption("--retries", "2")
        request.addOption("--fragment-retries", "2")
        request.addOption("--socket-timeout", "15")
        request.addOption("-P", workDir.absolutePath)
        request.addOption("-o", "%(title).150B.%(ext)s")

        if (client.isNotEmpty()) {
            request.addOption("--extractor-args", "youtube:player_client=$client")
        }

        if (mode == "audio") {
            val format = parts[3]
            val rate = parts[4]
            val allowedFormats = setOf("mp3", "m4a", "opus", "ogg", "wav", "flac")
            val allowedRates = setOf("64", "96", "128", "160", "192", "256", "320")
            if (!oneOf(format, allowedFormats) || !oneOf(rate, allowedRates)) return null

            request.addOption("-f", "bestaudio/best")
            request.addOption("-x")
            request.addOption("--audio-format", if (format == "ogg") "vorbis" else format)
            if (format != "wav" && format != "flac") {
                request.addOption("--audio-quality", rate + "K")
            }
        } else if (mode == "video") {
            val container = parts[3]
            val height = parts[4]
            val allowedContainers = setOf("mp4", "webm", "mkv")
            val allowedHeights = setOf("0", "2160", "1440", "1080", "720", "480", "360", "240", "144")
            if (!oneOf(container, allowedContainers) || !oneOf(height, allowedHeights)) return null

            var sort = if (height == "0") "res" else "res:$height"
            if (container == "mp4") sort += ",vcodec:h264,acodec:aac"
            if (container == "webm") sort += ",vcodec:vp9,acodec:opus"
            request.addOption("-f", "bv*+ba/b")
            request.addOption("-S", sort)
            request.addOption("--merge-output-format", container)
        } else {
            return null
        }

        return request
    }

    private fun requestDownload(parts: List<String>) {
        if (parts.size < 5 || !looksLikeUrl(parts[1])) {
            send("done", "fail", "That does not look like a valid link.")
            return
        }

        if (downloadRequest(parts, "") == null) {
            val mode = parts[2]
            send("done", "fail", if (mode == "audio" || mode == "video") "Invalid $mode options." else "Choose audio or video.")
            return
        }

        if (!workDir.exists()) workDir.mkdirs()

        val processId = "ZYX-" + UUID.randomUUID().toString()
        currentProcessId.set(processId)
        lastDownloadedFile = null

        lifecycleScope.launch {
            var lastError = "The download failed."
            var succeeded = false
            var cancelled = false
            try {
                withContext(Dispatchers.IO) {
                    for ((index, client) in playerClients.withIndex()) {
                        if (currentProcessId.get() == null) {
                            cancelled = true
                            break
                        }

                        val request = downloadRequest(parts, client) ?: break
                        val before = snapshotFiles()
                        try {
                            YoutubeDL.getInstance().execute(request, processId) { progress, etaInSeconds, line ->
                                val p = if (progress >= 0) String.format(Locale.US, "%.1f", progress) else "-1"
                                val eta = if (etaInSeconds >= 0) etaInSeconds.toString() else ""
                                send("progress", p, "", eta)

                                val l = line ?: ""
                                if (l.contains("[Merger]") || l.contains("[ExtractAudio]") || l.contains("[VideoRemuxer]") || l.contains("[FFmpeg")) {
                                    send("status", "Converting and saving...")
                                } else if (l.contains("Destination:")) {
                                    val name = l.substringAfter("Destination:").trim()
                                    if (name.isNotEmpty()) {
                                        val f = File(name)
                                        lastDownloadedFile = if (f.isAbsolute) f else File(workDir, name)
                                    }
                                }
                            }

                            val afterFile = detectNewFile(before)
                            if (afterFile != null) {
                                lastDownloadedFile = afterFile
                                exportToDownloads(afterFile)
                            }
                            succeeded = true
                            return@withContext
                        } catch (e: Exception) {
                            lastError = e.message ?: lastError
                            if (currentProcessId.get() == null || e.message?.contains("cancel", true) == true) {
                                cancelled = true
                                break
                            }
                            if (!isBlockedError(lastError) || index == playerClients.lastIndex) break
                            send("status", "Retrying with another client...")
                        }
                    }
                }

                when {
                    succeeded -> send("done", "ok")
                    cancelled -> send("done", "cancelled")
                    else -> send("done", "fail", friendlyError(lastError, "The download failed."))
                }
            } finally {
                currentProcessId.set(null)
            }
        }
    }

    private fun snapshotFiles(): Set<String> {
        return workDir.listFiles()?.map { it.absolutePath }?.toSet() ?: emptySet()
    }

    private fun detectNewFile(before: Set<String>): File? {
        val files = workDir.listFiles() ?: return null
        return files
            .filter { it.isFile && !before.contains(it.absolutePath) && !it.name.endsWith(".part") && !it.name.endsWith(".ytdl") }
            .maxByOrNull { it.lastModified() }
    }

    private fun exportToDownloads(file: File) {
        try {
            val name = file.name
            val lower = name.lowercase(Locale.US)
            val mime = when {
                lower.endsWith(".mp3") -> "audio/mpeg"
                lower.endsWith(".m4a") -> "audio/mp4"
                lower.endsWith(".opus") -> "audio/ogg"
                lower.endsWith(".ogg") -> "audio/ogg"
                lower.endsWith(".flac") -> "audio/flac"
                lower.endsWith(".wav") -> "audio/wav"
                lower.endsWith(".mp4") -> "video/mp4"
                lower.endsWith(".webm") -> "video/webm"
                lower.endsWith(".mkv") -> "video/x-matroska"
                else -> "application/octet-stream"
            }

            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                val isAudio = mime.startsWith("audio")
                val isVideo = mime.startsWith("video")
                val collection = when {
                    isAudio -> MediaStore.Audio.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY)
                    isVideo -> MediaStore.Video.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY)
                    else -> MediaStore.Downloads.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY)
                }

                val values = ContentValues().apply {
                    put(MediaStore.MediaColumns.DISPLAY_NAME, name)
                    put(MediaStore.MediaColumns.MIME_TYPE, mime)
                    put(MediaStore.MediaColumns.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS + "/ZYXTools")
                    put(MediaStore.MediaColumns.IS_PENDING, 1)
                }

                val resolver = contentResolver
                val uri = resolver.insert(collection, values)
                if (uri != null) {
                    resolver.openOutputStream(uri)?.use { out ->
                        FileInputStream(file).use { inp -> inp.copyTo(out) }
                    }
                    values.clear()
                    values.put(MediaStore.MediaColumns.IS_PENDING, 0)
                    resolver.update(uri, values, null, null)

                    // Keep work copy cleaned up (best-effort).
                    file.delete()
                    lastDownloadedFile = null
                    return
                }
            }

            // Legacy fallback: copy directly to public Downloads/ZYXTools.
            val destDir = File(Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOWNLOADS), "ZYXTools")
            if (!destDir.exists()) destDir.mkdirs()
            val dest = File(destDir, name)
            FileInputStream(file).use { inp ->
                dest.outputStream().use { out -> inp.copyTo(out) }
            }
            file.delete()
            lastDownloadedFile = dest
        } catch (_: Throwable) {
            // Best-effort; if export fails the file remains in workDir.
        }
    }

    private fun cancelDownload() {
        val id = currentProcessId.getAndSet(null) ?: return
        try {
            YoutubeDL.getInstance().destroyProcessById(id)
        } catch (_: Throwable) {
        }
    }

    private fun openFolder() {
        // Best-effort: open Downloads/ZYXTools location.
        try {
            val uri = Uri.parse("content://com.android.externalstorage.documents/document/primary:" +
                Environment.DIRECTORY_DOWNLOADS + "%2FZYXTools")
            val intent = Intent(Intent.ACTION_VIEW).apply {
                setDataAndType(uri, "vnd.android.document/root")
                addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
            }
            startActivity(intent)
        } catch (_: Throwable) {
            try {
                val intent = Intent(DownloadManager.ACTION_VIEW_DOWNLOADS)
                startActivity(intent)
            } catch (_: Throwable) {
                val f = lastDownloadedFile
                if (f != null && f.exists()) {
                    val u = androidx.core.content.FileProvider.getUriForFile(this, "$packageName.fileprovider", f)
                    val i = Intent(Intent.ACTION_VIEW).apply {
                        setDataAndType(u, "*/*")
                        addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                    }
                    startActivity(Intent.createChooser(i, "Open file"))
                }
            }
        }
    }

    inner class Bridge {
        @JavascriptInterface
        fun postMessage(message: String) {
            val parts = message.split('\t')
            val cmd = parts.getOrNull(0) ?: return

            when (cmd) {
                "ready" -> {
                    emitToolsState()
                    send("folder", publicDirLabel)
                }
                "info" -> requestInfo(parts.getOrNull(1) ?: "")
                "download" -> requestDownload(parts)
                "cancel" -> cancelDownload()
                "pickfolder" -> {
                    // Android uses app-managed Downloads/ZYXTools folder.
                    send("folder", publicDirLabel)
                }
                "openfolder" -> runOnUiThread { openFolder() }
                "credits" -> requestCredits()
            }
        }
    }
}
