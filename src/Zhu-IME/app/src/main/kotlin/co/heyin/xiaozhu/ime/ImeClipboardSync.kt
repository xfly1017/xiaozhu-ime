package co.heyin.xiaozhu.ime

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.util.Base64
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import org.json.JSONObject
import java.security.SecureRandom
import java.util.UUID
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

/** Encrypted, short-lived clipboard relay for the currently selected input method. */
internal class ImeClipboardSync(private val context: Context) {
    companion object {
        private var shared: ImeClipboardSync? = null
        private var users = 0

        @Synchronized fun acquire(context: Context): ImeClipboardSync {
            val instance = shared ?: ImeClipboardSync(context.applicationContext).also {
                shared = it
                it.start()
            }
            users++
            return instance
        }

        @Synchronized fun release() {
            if (users > 0) users--
            if (users == 0) {
                shared?.stop()
                shared = null
            }
        }

        @Synchronized fun captureRecent() {
            shared?.let { instance -> instance.handler.post { instance.capture(15_000L) } }
        }

        @Synchronized fun captureLocal(clip: ClipData) {
            shared?.let { instance -> instance.handler.post { instance.captureClip(clip) } }
        }
    }
    private val clipboard = context.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
    private val handler = Handler(Looper.getMainLooper())
    private val executor = Executors.newSingleThreadScheduledExecutor()
    private val client = OkHttpClient.Builder().callTimeout(10, TimeUnit.SECONDS).build()
    private val prefs = context.getSharedPreferences("ime_sync", Context.MODE_PRIVATE)
    private val diagnostics = context.getSharedPreferences("ime_clipboard_sync_state", Context.MODE_PRIVATE)
    private val media = "application/json; charset=utf-8".toMediaType()
    private var applied: String? = null
    private var lastId: String? = null
    @Volatile private var localVersion = 0L
    private data class Pending(val version: Long, val text: String, val created: Long)
    @Volatile private var pending: Pending? = null
    private val listener = ClipboardManager.OnPrimaryClipChangedListener { capture() }
    private val lan = ImeClipboardLan { item -> runCatching { accept(item); true }.getOrDefault(false) }
    private val seen = LinkedHashSet<String>()

    private fun start() {
        lan.start()
        clipboard.addPrimaryClipChangedListener(listener)
        diagnostics.edit().putLong("startedAt", System.currentTimeMillis()).apply()
        handler.post { capture(15_000L) }
        executor.scheduleWithFixedDelay({ runCatching {
            val queued = pending
            if (queued != null) {
                if (SystemClock.elapsedRealtime() - queued.created < 120_000L) publish(queued.text)
                if (pending == queued) pending = null
            }
            poll()
        }.onFailure { error ->
            diagnostics.edit().putString("lastErrorType", error.javaClass.simpleName)
                .putLong("lastErrorAt", System.currentTimeMillis()).apply()
        } }, 0, 2, TimeUnit.SECONDS)
    }

    private fun stop() {
        lan.stop()
        clipboard.removePrimaryClipChangedListener(listener)
        executor.shutdownNow()
        handler.removeCallbacksAndMessages(null)
    }

    private fun capture(maxAgeMillis: Long? = null) {
        diagnostics.edit().putLong("captureCallbackAt", System.currentTimeMillis()).apply()
        val clip = clipboard.primaryClip ?: run {
            diagnostics.edit().putString("captureStatus", "unavailable").apply()
            return
        }
        captureClip(clip, maxAgeMillis)
    }

    private fun captureClip(clip: ClipData, maxAgeMillis: Long? = null) {
        if (clip.itemCount == 0) return
        if (maxAgeMillis != null && System.currentTimeMillis() - clip.description.timestamp > maxAgeMillis) return
        if (clip.description.extras?.getBoolean("android.content.extra.IS_SENSITIVE") == true) {
            diagnostics.edit().putString("captureStatus", "sensitive_skipped").apply()
            localVersion++
            pending = null
            return
        }
        val value = clip.getItemAt(0).text?.toString() ?: return
        if (value == applied && clip.description.label?.toString() == "FocusInput") return
        if (pending?.text == value) return
        applied = null
        localVersion++
        if (value.isEmpty() || value.toByteArray(Charsets.UTF_8).size > 32000) return
        pending = Pending(localVersion, value, SystemClock.elapsedRealtime())
        diagnostics.edit().putString("captureStatus", "queued")
            .putInt("capturedBytes", value.toByteArray(Charsets.UTF_8).size)
            .putLong("capturedAt", System.currentTimeMillis()).apply()
    }

    private fun request(method: String, body: JSONObject? = null): JSONObject {
        val token = prefs.getString("token", null) ?: error("account unavailable")
        val builder = Request.Builder().url("https://43.142.18.64/ime/sync/v1/clipboard")
            .header("Authorization", "Bearer $token")
        if (method == "PUT") builder.put(body.toString().toRequestBody(media))
        client.newCall(builder.build()).execute().use {
            diagnostics.edit().putInt("lastHttpStatus", it.code).apply()
            check(it.isSuccessful)
            return JSONObject(it.body?.string() ?: error("empty response"))
        }
    }

    private fun publish(value: String) {
        check(ImeTransferKey.hasKey())
        val device = prefs.getString("deviceId", null) ?: return
        val id = UUID.randomUUID().toString().replace("-", "")
        val nonce = ByteArray(12).also { SecureRandom().nextBytes(it) }
        val cipher = ImeTransferKey.encryptor(nonce)
        cipher.updateAAD("focus-clipboard-v1".toByteArray(Charsets.US_ASCII))
        val blob = Base64.encodeToString(nonce + cipher.doFinal(value.toByteArray(Charsets.UTF_8)),
            Base64.URL_SAFE or Base64.NO_PADDING or Base64.NO_WRAP)
        val message = JSONObject().put("deviceId", device).put("messageId", id).put("blob", blob)
        val peers = ImeTransferService.onlinePeers.filter { it.kind == "windows-ime" || it.kind == "android-ime" }
        val delivered = peers.count { runCatching { lan.send(it.host, message) }.isSuccess }
        diagnostics.edit().putInt("lastLanPeers", peers.size).putInt("lastLanDelivered", delivered).apply()
        if (peers.isEmpty() || delivered != peers.size) request("PUT", message)
        lastId = id
        diagnostics.edit().putLong("publishedAt", System.currentTimeMillis())
            .putString("publishRoute", if (peers.isNotEmpty() && delivered == peers.size) "lan" else "relay")
            .remove("lastErrorType").apply()
    }

    private fun poll() {
        if (!ImeTransferKey.hasKey()) return
        val item = request("GET").optJSONObject("message") ?: return
        accept(item)
    }

    @Synchronized private fun accept(item: JSONObject) {
        val id = item.getString("messageId")
        if (id == lastId || seen.contains(id) || item.getString("deviceId") == prefs.getString("deviceId", null)) return
        val bytes = Base64.decode(item.getString("blob"), Base64.URL_SAFE or Base64.NO_PADDING or Base64.NO_WRAP)
        require(bytes.size >= 28)
        val cipher = ImeTransferKey.decryptor(bytes.copyOfRange(0, 12))
        cipher.updateAAD("focus-clipboard-v1".toByteArray(Charsets.US_ASCII))
        val value = cipher.doFinal(bytes, 12, bytes.size - 12).toString(Charsets.UTF_8)
        require(value.toByteArray(Charsets.UTF_8).size <= 32000)
        if (seen.size >= 1024) seen.clear()
        seen.add(id)
        val version = localVersion
        lastId = id
        handler.post {
            if (version == localVersion) {
                applied = value
                clipboard.setPrimaryClip(ClipData.newPlainText("FocusInput", value))
                diagnostics.edit().putLong("appliedAt", System.currentTimeMillis()).apply()
            }
        }
    }
}
