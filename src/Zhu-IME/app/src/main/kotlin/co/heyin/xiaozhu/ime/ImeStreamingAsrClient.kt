package co.heyin.xiaozhu.ime

import android.content.Context
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.MediaRecorder
import android.os.Handler
import android.os.Looper
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener
import okio.ByteString.Companion.toByteString
import org.json.JSONObject
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean

internal class ImeStreamingAsrClient(
    context: Context,
    private val onPartial: (String) -> Unit,
    private val onFinal: (String) -> Unit,
    private val onError: (String) -> Unit,
) {
    private val appContext = context.applicationContext
    private val main = Handler(Looper.getMainLooper())
    private val holding = AtomicBoolean(true)
    private val closed = AtomicBoolean(false)
    @Volatile private var socket: WebSocket? = null
    @Volatile private var recorder: AudioRecord? = null
    private val audioLock = Any()
    private val pending = ArrayList<ByteArray>()
    private var readySocket: WebSocket? = null
    private var recordingEnded = false

    fun start() {
        Thread({ record() }, "ime-voice-capture").start()
        Thread({
            val access = runCatching { accessToken() }.getOrElse {
                fail(it.message ?: "语音服务暂不可用，请重试")
                return@Thread
            }
            if (closed.get()) return@Thread
            val request = Request.Builder().url("wss://43.142.18.64/ime/asr/v1")
                .header("Authorization", "Bearer $access").build()
            socket = http.newWebSocket(request, listener)
            if (closed.get()) socket?.cancel()
        }, "ime-voice-connect").start()
    }

    private val listener = object : WebSocketListener() {
            override fun onOpen(webSocket: WebSocket, response: Response) {
                synchronized(audioLock) {
                    if (closed.get()) { webSocket.cancel(); return }
                    readySocket = webSocket
                    pending.forEach { webSocket.send(it.toByteString()) }
                    pending.clear()
                    if (recordingEnded) webSocket.send("stop")
                }
            }

            override fun onMessage(webSocket: WebSocket, text: String) {
                if (closed.get()) return
                val event = runCatching { JSONObject(text) }.getOrNull() ?: return
                val value = event.optString("text")
                when (event.optString("type")) {
                    "partial" -> main.post { if (!closed.get()) onPartial(value) }
                    "final" -> main.post { if (closed.compareAndSet(false, true)) onFinal(value) }
                    "error" -> main.post {
                        if (closed.compareAndSet(false, true)) onError(event.optString("message"))
                    }
                }
            }

            override fun onFailure(webSocket: WebSocket, t: Throwable, response: Response?) {
                holding.set(false)
                runCatching { recorder?.stop() }
                main.post {
                    if (closed.compareAndSet(false, true)) {
                        if (response?.code == 401) prefs().edit().remove("token").apply()
                        val detail = runCatching { JSONObject(response?.body?.string() ?: "{}").optString("message") }
                            .getOrDefault("")
                        onError(detail.ifBlank { "无法连接语音服务，请检查网络后重试" })
                    }
                }
            }

            override fun onClosed(webSocket: WebSocket, code: Int, reason: String) {
                if (!closed.get()) fail("语音连接已结束，请重试")
            }

            override fun onClosing(webSocket: WebSocket, code: Int, reason: String) {
                webSocket.close(code, reason)
            }
        }

    private fun prefs() = appContext.getSharedPreferences("ime_voice_access", Context.MODE_PRIVATE)

    private fun accessToken(): String {
        prefs().getString("token", "")?.takeIf { it.isNotBlank() }?.let { return it }
        val request = Request.Builder().url("https://43.142.18.64/ime/asr/register")
            .post(ByteArray(0).toRequestBody()).build()
        http.newCall(request).execute().use { response ->
            val value = runCatching { JSONObject(response.body?.string() ?: "{}") }.getOrDefault(JSONObject())
            if (!response.isSuccessful) error(value.optString("message").ifBlank { "语音开通失败，请稍后重试" })
            val token = value.optString("token")
            check(token.length in 32..128) { "语音开通失败，请稍后重试" }
            check(prefs().edit().putString("token", token).commit()) { "语音配置保存失败，请重试" }
            return token
        }
    }

    fun stop() {
        holding.set(false)
        runCatching { recorder?.stop() }
    }

    fun cancel() {
        holding.set(false)
        closed.set(true)
        runCatching { recorder?.stop() }
        socket?.cancel()
    }

    private fun record() {
        if (!holding.get()) {
            fail("没有录到声音，请重新长按")
            return
        }
        val minBuffer = AudioRecord.getMinBufferSize(16_000, AudioFormat.CHANNEL_IN_MONO,
            AudioFormat.ENCODING_PCM_16BIT)
        if (minBuffer <= 0) {
            fail("麦克风启动失败")
            return
        }
        val audio = runCatching {
            AudioRecord(MediaRecorder.AudioSource.MIC, 16_000, AudioFormat.CHANNEL_IN_MONO,
                AudioFormat.ENCODING_PCM_16BIT, maxOf(minBuffer, 12_800))
        }.getOrNull()
        if (audio == null || audio.state != AudioRecord.STATE_INITIALIZED) {
            audio?.release()
            fail("麦克风启动失败")
            return
        }
        recorder = audio
        var bytesSent = 0
        try {
            audio.startRecording()
            val buffer = ByteArray(6_400)
            while (holding.get() && !closed.get() && bytesSent < 960_000) {
                val count = audio.read(buffer, 0, buffer.size, AudioRecord.READ_BLOCKING)
                if (count <= 0) break
                synchronized(audioLock) {
                    val chunk = buffer.copyOf(count)
                    val ready = readySocket
                    if (ready == null) pending.add(chunk)
                    else ready.send(chunk.toByteString())
                }
                bytesSent += count
            }
        } catch (_: IllegalStateException) {
            if (holding.get() && !closed.get()) { fail("录音中断，请重试"); return }
        } finally {
            recorder = null
            runCatching { audio.stop() }
            audio.release()
        }
        if (!closed.get()) {
            if (bytesSent > 0) synchronized(audioLock) {
                recordingEnded = true
                readySocket?.send("stop")
            } else fail("没有录到声音，请重新长按")
        }
    }

    private fun fail(message: String) {
        holding.set(false)
        runCatching { recorder?.stop() }
        socket?.cancel()
        main.post { if (closed.compareAndSet(false, true)) onError(message) }
    }

    companion object {
        private val http = OkHttpClient.Builder().connectTimeout(5, TimeUnit.SECONDS)
            .callTimeout(12, TimeUnit.SECONDS).readTimeout(12, TimeUnit.SECONDS).build()
    }
}
