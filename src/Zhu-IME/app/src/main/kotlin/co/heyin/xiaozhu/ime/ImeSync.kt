package co.heyin.xiaozhu.ime

import android.app.job.JobInfo
import android.app.job.JobScheduler
import android.content.ComponentName
import android.content.Context
import android.net.ConnectivityManager
import android.net.Network
import android.net.NetworkCapabilities
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.util.Log
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import org.json.JSONObject
import java.io.IOException
import java.security.MessageDigest
import java.util.UUID
import kotlin.jvm.JvmOverloads
import kotlin.jvm.JvmStatic
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

/** Device-local learning stays separate from the account aggregate. */
object ImeSync {
    enum class PairResult { SYNCED, PENDING_SYNC, FAILED }
    private const val SERVER = "https://43.142.18.64"
    private const val PREFS = "ime_sync"
    private const val LOCAL = "adaptive_phrases"
    private val client = OkHttpClient.Builder().callTimeout(15, TimeUnit.SECONDS).build()
    private val executor = Executors.newSingleThreadScheduledExecutor()
    private val main = Handler(Looper.getMainLooper())
    private val mediaType = "application/json; charset=utf-8".toMediaType()
    private const val JOB_ID = 30
    private var networkHooked = false
    private var cacheText: String? = null
    private var localSnapshotValues: Map<String, *>? = null
    private var localSnapshotText: String? = null
    private var cacheSelections = emptyMap<String, Int>()
    private var cachePhrases = emptyMap<String, String>()

    fun accountLearning(context: Context): String? =
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getString("accountLearning", null)

    @Synchronized
    private fun refreshCache(context: Context) {
        val snapshot = accountLearning(context)
        if (snapshot == cacheText) return
        val selected = HashMap<String, Int>()
        val phrases = HashMap<String, String>()
        snapshot?.lineSequence()?.drop(1)?.forEach { line ->
            val fields = line.split('\t')
            if (fields.size == 3 && fields[0] == "S") {
                fields[2].toIntOrNull()?.let { selected[fields[1]] = it }
            } else if (fields.size == 4 && fields[0] == "P") {
                phrases[fields[1]] = fields[2]
            }
        }
        cacheText = snapshot
        cacheSelections = selected
        cachePhrases = phrases
    }

    @Synchronized
    fun selectedCount(context: Context, word: String): Int {
        refreshCache(context)
        return cacheSelections[word] ?: 0
    }

    @Synchronized
    fun preferred(context: Context, code: String): String? {
        refreshCache(context)
        return cachePhrases[code]
    }

    fun hasAccount(context: Context): Boolean =
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).contains("token")

    fun pairingUriFromQr(value: String): Uri? {
        if (value.length > 512) return null
        val url = Uri.parse(value)
        val server = Uri.parse(SERVER)
        val parts = url.pathSegments
        val id = parts.getOrNull(3)
        val fragment = url.fragment.orEmpty().split('.', limit = 2)
        val secret = fragment.firstOrNull()
        val key = fragment.getOrNull(1)
        if (url.scheme != "https" || url.authority != server.authority ||
            url.encodedUserInfo != null || url.query != null ||
            parts.size != 4 || parts.take(3) != listOf("ime", "sync", "pair") ||
            id?.matches(Regex("[A-Za-z0-9_-]{16,80}")) != true ||
            secret?.matches(Regex("[A-Za-z0-9_-]{32,128}")) != true ||
            key?.matches(Regex("[A-Za-z0-9_-]{43}")) == false) return null
        val target = Uri.Builder().scheme("focusime").authority("pair")
            .appendQueryParameter("base", SERVER)
            .appendQueryParameter("id", id)
            .appendQueryParameter("secret", secret)
        if (key != null) target.appendQueryParameter("key", key)
        return target.build()
    }

    fun claim(context: Context, uri: Uri, finished: (PairResult) -> Unit) {
        val base = uri.getQueryParameter("base")
        val id = uri.getQueryParameter("id")
        val secret = uri.getQueryParameter("secret")
        val key = uri.getQueryParameter("key")
        if (uri.scheme != "focusime" || uri.host != "pair" || base != SERVER ||
            id?.matches(Regex("[A-Za-z0-9_-]{16,80}")) != true ||
            secret?.matches(Regex("[A-Za-z0-9_-]{32,128}")) != true ||
            key?.matches(Regex("[A-Za-z0-9_-]{43}")) == false) {
            finished(PairResult.FAILED)
            return
        }
        val app = context.applicationContext
        executor.execute {
            val result = try {
                val response = call("POST", "/ime/sync/v1/pairings/$id/claim", null,
                    JSONObject().put("claimSecret", secret))
                val token = response.getString("token")
                require(token.length >= 32)
                val prefs = app.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
                if (key != null) {
                    val fingerprint = ImeKnowledgeCrypto.installKey(
                        key, prefs.getString("knowledgeKeyFingerprint", null))
                    ImeTransferKey.install(key)
                    check(prefs.edit().putString("knowledgeKeyFingerprint", fingerprint).commit())
                }
                val device = prefs.getString("deviceId", null)
                    ?: UUID.randomUUID().toString().replace("-", "")
                check(prefs.edit().putString("token", token).putString("deviceId", device)
                    .putLong("lastRefresh", System.currentTimeMillis()).commit())
                ensureScheduled(app)
                try {
                    syncNow(app)
                    check(prefs.edit().putInt("rimeFails", 0)
                        .putLong("rimeCheckedAt", System.currentTimeMillis()).commit())
                    PairResult.SYNCED
                } catch (error: Exception) {
                    Log.w("ImeSync", "Initial sync deferred: ${error.javaClass.simpleName}")
                    noteSyncFailure(prefs)
                    PairResult.PENDING_SYNC
                }
            } catch (_: Exception) {
                PairResult.FAILED
            }
            main.post { finished(result) }
        }
    }

    @JvmStatic
    @JvmOverloads
    fun catchUp(context: Context, done: (() -> Unit)? = null) {
        enqueue(context, force = false, finished = done?.let { callback -> { _: Boolean -> callback() } })
    }

    fun schedule(context: Context) = catchUp(context)

    fun ensureScheduled(context: Context) {
        val app = context.applicationContext
        val prefs = app.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        if (!hasAccount(app) || !prefs.getBoolean("rimeSyncEnabled", true)) {
            cancelScheduled(app)
            return
        }
        val scheduler = app.getSystemService(JobScheduler::class.java) ?: return
        if (scheduler.getPendingJob(JOB_ID) == null) {
            val info = JobInfo.Builder(JOB_ID, ComponentName(app, ImeSyncJob::class.java))
                .setPeriodic(ImeSyncGate.INTERVAL_MS)
                .setRequiredNetworkType(JobInfo.NETWORK_TYPE_ANY)
                .setPersisted(true)
                .build()
            val result = scheduler.schedule(info)
            Log.i("ImeSync", if (result == JobScheduler.RESULT_SUCCESS) "Background sync scheduled" else "Background sync schedule rejected")
        }
        hookNetwork(app)
    }

    fun cancelScheduled(context: Context) {
        context.applicationContext.getSystemService(JobScheduler::class.java)?.cancel(JOB_ID)
    }

    private fun enqueue(context: Context, force: Boolean, finished: ((Boolean) -> Unit)?) {
        val app = context.applicationContext
        if (!force) ensureScheduled(app)
        executor.execute {
            val ok = runCatching { runAuto(app, force) }.onFailure {
                Log.w("ImeSync", "Sync failed: ${it.javaClass.simpleName}")
            }.isSuccess
            if (finished != null) main.post { finished(ok) }
        }
    }

    private fun runAuto(context: Context, force: Boolean) {
        val prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        if (!hasAccount(context)) {
            cancelScheduled(context)
            if (force) error("account unavailable")
            return
        }
        if (!force && !prefs.getBoolean("rimeSyncEnabled", true)) {
            cancelScheduled(context)
            return
        }
        val now = System.currentTimeMillis()
        if (!ImeSyncGate.due(
                now,
                prefs.getLong("rimeCheckedAt", 0L),
                prefs.getLong("rimeAttemptAt", 0L),
                prefs.getInt("rimeFails", 0),
                force,
            )) {
            Log.i("ImeSync", "Skip automatic sync")
            return
        }
        if (!online(context)) {
            Log.i("ImeSync", "Skip sync, network unavailable")
            if (force) throw IOException("offline")
            return
        }
        check(prefs.edit().putLong("rimeAttemptAt", now).commit())
        try {
            syncNow(context)
            check(prefs.edit().putInt("rimeFails", 0)
                .putLong("rimeCheckedAt", System.currentTimeMillis()).commit())
        } catch (error: Exception) {
            noteSyncFailure(prefs)
            Log.w("ImeSync", "Sync retry deferred: ${error.javaClass.simpleName}")
            throw error
        }
    }

    private fun noteSyncFailure(prefs: android.content.SharedPreferences) {
        val fails = prefs.getInt("rimeFails", 0)
        check(prefs.edit().putInt("rimeFails", (fails + 1).coerceAtMost(6))
            .putLong("rimeAttemptAt", System.currentTimeMillis()).commit())
    }

    private fun online(context: Context): Boolean = try {
        val manager = context.getSystemService(ConnectivityManager::class.java) ?: return false
        val network = manager.activeNetwork ?: return false
        val caps = manager.getNetworkCapabilities(network) ?: return false
        caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET)
    } catch (error: SecurityException) {
        Log.w("ImeSync", "Network state unavailable")
        false
    }

    private fun hookNetwork(context: Context) {
        if (networkHooked) return
        val manager = context.getSystemService(ConnectivityManager::class.java) ?: return
        try {
            manager.registerDefaultNetworkCallback(object : ConnectivityManager.NetworkCallback() {
                override fun onAvailable(network: Network) {
                    catchUp(context)
                }
            })
            networkHooked = true
        } catch (error: SecurityException) {
            Log.w("ImeSync", "Network callback unavailable")
        } catch (error: RuntimeException) {
            Log.w("ImeSync", "Network callback unavailable")
        }
    }

    @Synchronized
    fun localSnapshot(context: Context): String {
        val values = context.getSharedPreferences(LOCAL, Context.MODE_PRIVATE).all
        if (values == localSnapshotValues) localSnapshotText?.let { return it }
        val output = StringBuilder("focus-learning-v1\n")
        values.keys.filter { it.startsWith("selected_") }.sorted().forEach { key ->
            val word = key.removePrefix("selected_")
            val count = values[key] as? Int ?: return@forEach
            if (word.isNotEmpty() && word.length <= 32 && !word.any { it == '\t' || it == '\n' } &&
                count in 1..20) output.append("S\t$word\t$count\n")
        }
        values.keys.filter { it.matches(Regex("value_([2-9]{4,64}|[a-z]{4,64})")) }.sorted().forEach { key ->
            val code = key.removePrefix("value_")
            val word = values[key] as? String ?: return@forEach
            val count = values["count_$code"] as? Int ?: return@forEach
            if (word.isNotEmpty() && word.length <= 32 && !word.any { it == '\t' || it == '\n' } &&
                count in 1..2) output.append("P\t$code\t$word\t$count\n")
        }
        return output.toString().also {
            localSnapshotValues = values
            localSnapshotText = it
        }
    }

    private fun syncNow(context: Context) {
        val prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        var token = prefs.getString("token", null) ?: return
        if (System.currentTimeMillis() - prefs.getLong("lastRefresh", 0L) >= 7L * 86400_000L) {
            val renewed = call("POST", "/ime/sync/v1/auth/refresh", token, JSONObject())
                .getString("token")
            check(prefs.edit().putString("token", renewed)
                .putLong("lastRefresh", System.currentTimeMillis()).commit())
            token = renewed
        }
        val matureFailure = runCatching { syncMature(context, prefs, token) }.exceptionOrNull()
        val knowledgeFailure = runCatching { syncKnowledge(context, prefs, token) }.exceptionOrNull()
        if (matureFailure != null || knowledgeFailure != null) {
            val stages = listOfNotNull(
                matureFailure?.let { "mature-learning=${it.javaClass.simpleName}" },
                knowledgeFailure?.let { "knowledge=${it.javaClass.simpleName}" },
            )
            throw IOException("Sync incomplete: ${stages.joinToString()}", matureFailure ?: knowledgeFailure)
        }
    }

    private fun digest(value: String): String = MessageDigest.getInstance("SHA-256")
        .digest(value.toByteArray(Charsets.UTF_8)).joinToString("") { "%02x".format(it) }

    fun syncLearningNow(context: Context, finished: (Boolean) -> Unit) {
        enqueue(context, force = true, finished = finished)
    }

    private fun syncMature(context: Context, prefs: android.content.SharedPreferences, token: String) {
        if (!prefs.getBoolean("matureSyncEnabled",true)) return
        try {
            check(ImeKnowledgeCrypto.hasKey()) { "pairing key unavailable" }
            repeat(4) {
                val remote=call("GET","/ime/sync/v1/mature-learning",token,null)
                val blob=remote.optString("blob").takeIf { it.isNotEmpty() && it!="null" }
                val plain=blob?.let { ImeKnowledgeCrypto.decryptMature(it) }
                if (plain!=null) MatureInputCore.mergeLearning(context,plain)
                val local=MatureInputCore.exportLearning(context)
                if (local!=plain) {
                    try {
                        call("PUT","/ime/sync/v1/mature-learning",token,JSONObject()
                            .put("expectedRevision",remote.getLong("revision"))
                            .put("blob",ImeKnowledgeCrypto.encryptMature(local)))
                    } catch (error: IOException) {
                        if (error.message=="sync HTTP 409") return@repeat
                        throw error
                    }
                }
                check(prefs.edit().putLong("matureLastSuccess",System.currentTimeMillis())
                    .putInt("matureBytes",local.toByteArray(Charsets.UTF_8).size)
                    .remove("matureError").commit())
                return
            }
            error("learning sync busy")
        } catch (error: Exception) {
            prefs.edit().putString("matureError",error.javaClass.simpleName).commit()
            throw error
        }
    }

    private fun syncKnowledge(context: Context, prefs: android.content.SharedPreferences, token: String) {
        if (!ImeKnowledgeCrypto.hasKey()) return
        val remote = call("GET", "/ime/sync/v1/knowledge", token, null)
        val revision = remote.getLong("revision")
        val blob = remote.optString("blob").takeIf { it.isNotEmpty() && it != "null" }
        val local = ImeBackup.knowledgePacksSnapshot(context)
        val localDigest = digest(local)
        val previousDigest = prefs.getString("knowledgeDigest", null)
        val previousRevision = prefs.getLong("knowledgeRevision", 0L)
        if (blob == null) {
            publishKnowledge(context, prefs, token, 0L, local)
            return
        }
        val document = ImeKnowledgeData.parse(ImeKnowledgeCrypto.decrypt(blob))
        val remoteDigest = digest(document.packs)
        if (localDigest == remoteDigest) {
            prefs.edit().putString("knowledgeDigest", localDigest)
                .putLong("knowledgeRevision", revision).remove("knowledgeConflict").apply()
            return
        }
        if (local == "[]" && previousDigest == null ||
            previousDigest == localDigest && previousRevision < revision) {
            ImeBackup.replaceKnowledgePacks(context, document.packs)
            prefs.edit().putString("knowledgeDigest", remoteDigest)
                .putLong("knowledgeRevision", revision).remove("knowledgeConflict").apply()
            return
        }
        if (previousDigest == remoteDigest && previousRevision == revision) {
            publishKnowledge(context, prefs, token, revision, local)
            return
        }
        prefs.edit().putString("knowledgeConflict", "词库两端同时改变，已保留本机和云端版本").apply()
        throw IOException("knowledge sync conflict")
    }

    private fun publishKnowledge(context: Context, prefs: android.content.SharedPreferences,
                                 token: String, revision: Long, packs: String) {
        val plain = ImeKnowledgeData.build(context)
        val sealed = ImeKnowledgeCrypto.encrypt(plain)
        val saved = call("PUT", "/ime/sync/v1/knowledge", token,
            JSONObject().put("expectedRevision", revision).put("blob", sealed))
        check(prefs.edit().putString("knowledgeDigest", digest(packs))
            .putLong("knowledgeRevision", saved.getLong("revision"))
            .remove("knowledgeConflict").commit())
    }

    fun knowledgeStatus(context: Context): String? =
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getString("knowledgeConflict", null)

    fun hasKnowledgeKey(): Boolean = ImeKnowledgeCrypto.hasKey()

    private fun call(method: String, path: String, token: String?, body: JSONObject?): JSONObject {
        val request = Request.Builder().url(SERVER + path).apply {
            if (token != null) header("Authorization", "Bearer $token")
            if (method == "POST") post(body!!.toString().toRequestBody(mediaType))
            if (method == "PUT") put(body!!.toString().toRequestBody(mediaType))
        }.build()
        client.newCall(request).execute().use { response ->
            if (!response.isSuccessful) throw IOException("sync HTTP ${response.code}")
            return JSONObject(response.body?.string() ?: throw IOException("empty sync response"))
        }
    }
}
