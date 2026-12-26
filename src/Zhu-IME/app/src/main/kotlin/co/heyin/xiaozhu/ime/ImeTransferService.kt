package co.heyin.xiaozhu.ime

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.ComponentName
import android.content.ServiceConnection
import android.os.Binder
import android.os.IBinder
import java.net.ServerSocket
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

/** Keeps the paired LAN receiver available independently of the file page. */
class ImeTransferService : Service() {
    private val workers = Executors.newCachedThreadPool()
    private var listener: ServerSocket? = null
    private var discovery: LanTransferDiscovery? = null
    private data class Pending(val latch: CountDownLatch = CountDownLatch(1), @Volatile var allowed: Boolean = false)
    private val pending = ConcurrentHashMap<Int, Pending>()
    private var nextRequest = 100
    private var clipboardSync: ImeClipboardSync? = null
    private var receiverStarted = false

    override fun onCreate() {
        super.onCreate()
        createChannel()
        active = this
        ensureReceiver()
    }

    private fun ensureReceiver() {
        if (receiverStarted) return
        if (!ImeSync.hasAccount(this) || !ImeTransferKey.hasKey()) {
            return
        }
        receiverStarted = true
        val id = getSharedPreferences("ime_sync", MODE_PRIVATE).getString("deviceId", null)
        clipboardSync = ImeClipboardSync.acquire(this)
        if (id != null) discovery = LanTransferDiscovery(id, "android-ime", 18766,
            ImeTransferKey::sign) { peers -> onlinePeers = peers }.also { it.start() }
        workers.execute { receiveLoop() }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        when (intent?.action) {
            ACTION_ACCEPT, ACTION_REJECT -> {
                val request = intent.getIntExtra("request", -1)
                pending[request]?.let {
                    it.allowed = intent.action == ACTION_ACCEPT
                    it.latch.countDown()
                }
                (getSystemService(NOTIFICATION_SERVICE) as NotificationManager).cancel(request)
            }
        }
        // Notification actions may start an already bound service; do not retain
        // an independent started-service lifetime after handling the action.
        stopSelf(startId)
        return START_NOT_STICKY
    }

    private fun receiveLoop() {
        try {
            ServerSocket(18766).use { server ->
                listener = server
                saveStatus("等待局域网文件")
                while (!server.isClosed) {
                    val client = server.accept()
                    workers.execute {
                        client.use {
                            runCatching { ImeTransferProtocol.receive(this, it, ::confirm) }
                                .onSuccess { file -> saveStatus("已接收 ${file.name}，校验通过") }
                                .onFailure { error -> saveStatus("接收失败：${error.message ?: error.javaClass.simpleName}") }
                        }
                    }
                }
            }
        } catch (error: Exception) {
            if (listener?.isClosed != true) saveStatus("接收服务未启动：${error.message}")
        }
    }

    private fun confirm(device: String, name: String, size: Long): Boolean {
        if (!getSharedPreferences("ime_transfer", MODE_PRIVATE).getBoolean("confirmReceive", false)) return true
        val request = synchronized(this) { ++nextRequest }
        val answer = Pending()
        pending[request] = answer
        val manager = getSystemService(NOTIFICATION_SERVICE) as NotificationManager
        val accept = actionIntent(ACTION_ACCEPT, request)
        val reject = actionIntent(ACTION_REJECT, request)
        manager.notify(request, Notification.Builder(this, CHANNEL)
            .setSmallIcon(android.R.drawable.stat_sys_download)
            .setContentTitle("确认接收 $name")
            .setContentText("来自 $device · $size 字节")
            .setAutoCancel(false)
            .addAction(android.R.drawable.ic_input_add, "接收", accept)
            .addAction(android.R.drawable.ic_delete, "拒绝", reject)
            .build())
        val accepted = answer.latch.await(55, TimeUnit.SECONDS) && answer.allowed
        pending.remove(request)
        manager.cancel(request)
        return accepted
    }

    private fun actionIntent(action: String, request: Int): PendingIntent = PendingIntent.getService(
        this, request * 3 + if (action == ACTION_ACCEPT) 1 else 2,
        Intent(this, ImeTransferService::class.java).setAction(action).putExtra("request", request),
        PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE)

    private fun createChannel() {
        (getSystemService(NOTIFICATION_SERVICE) as NotificationManager).createNotificationChannel(
            NotificationChannel(CHANNEL, "文件快传", NotificationManager.IMPORTANCE_DEFAULT))
    }

    private fun saveStatus(value: String) {
        getSharedPreferences("ime_transfer", MODE_PRIVATE).edit().putString("status", value).apply()
    }

    override fun onDestroy() {
        if (active === this) active = null
        if (clipboardSync != null) ImeClipboardSync.release()
        clipboardSync = null
        discovery?.stop()
        listener?.close()
        workers.shutdownNow()
        onlinePeers = emptyList()
        super.onDestroy()
    }

    override fun onBind(intent: Intent?): IBinder {
        ensureReceiver()
        return Binder()
    }

    companion object {
        private const val CHANNEL = "ime-transfer"
        private const val ACTION_ACCEPT = "ime.transfer.ACCEPT"
        private const val ACTION_REJECT = "ime.transfer.REJECT"
        @Volatile internal var onlinePeers: List<LanTransferDiscovery.Peer> = emptyList()
            private set
        private var active: ImeTransferService? = null
        private val bindings = HashMap<Context, ServiceConnection>()

        fun start(context: Context) {
            // The system-bound IME owns the persistent receiver. Activities hold
            // their own binding only while alive; boot broadcasts do not start a FGS.
            if (context !is ZhuInputMethodService && context !is android.app.Activity) return
            active?.ensureReceiver()
            if (bindings.containsKey(context)) return
            val connection = object : ServiceConnection {
                override fun onServiceConnected(name: ComponentName?, service: IBinder?) {
                    active?.ensureReceiver()
                }
                override fun onServiceDisconnected(name: ComponentName?) = Unit
            }
            if (context.bindService(Intent(context, ImeTransferService::class.java), connection, Context.BIND_AUTO_CREATE))
                bindings[context] = connection
        }

        fun release(context: Context) {
            bindings.remove(context)?.let { context.unbindService(it) }
        }
    }
}
