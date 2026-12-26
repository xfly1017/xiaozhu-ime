package co.heyin.xiaozhu.ime

import android.content.ContentProvider
import android.content.ContentValues
import android.content.Context
import android.database.MatrixCursor
import android.net.Uri
import android.os.Binder
import android.os.Bundle
import android.os.Process
import android.util.Log
import java.io.File
import java.io.FileOutputStream

internal object LearningDiagnostics {
    private const val LIMIT = 32768L
    private val reasons = setOf("learning capacity reached", "learning document too large",
        "learning lock failed", "learning read failed", "invalid learning reading",
        "learning input rejected", "learning path required", "invalid learned reading",
        "save write failed", "atomic snapshot save failed", "snapshot section too large",
        "snapshot write failed", "snapshot flush failed", "snapshot replace failed",
        "unsupported learning format", "snapshot checksum mismatch", "Check failed.")

    fun failure(context: Context, stage: String, error: Throwable) {
        val safeStage = if (stage in setOf("sync_schedule", "diagnostic_self_test")) stage else "local_learn_save"
        val reason = error.message?.takeIf { it in reasons } ?: "unclassified"
        val type = when (error) {
            is IllegalStateException -> "IllegalStateException"
            is IllegalArgumentException -> "IllegalArgumentException"
            is java.io.IOException -> "IOException"
            else -> "Other"
        }
        runCatching { append(context, "$safeStage\t$type\t$reason") }
            .onFailure { Log.e("FocusImeLearning", "diagnostic_persist_failed") }
    }

    @Synchronized private fun append(context: Context, event: String) {
        val file = File(context.filesDir, "learning-diagnostics.tsv")
        val previous = File(context.filesDir, "learning-diagnostics.previous.tsv")
        if (file.length() >= LIMIT) {
            check(!previous.exists() || previous.delete())
            check(file.renameTo(previous))
        }
        FileOutputStream(file, true).use {
            it.write("${System.currentTimeMillis()}\t$event\n".toByteArray(Charsets.UTF_8))
            it.fd.sync()
        }
    }

    @Synchronized fun read(context: Context): List<String> =
        listOf("learning-diagnostics.previous.tsv", "learning-diagnostics.tsv").flatMap {
            val file = File(context.filesDir, it)
            if (file.exists()) file.readLines(Charsets.UTF_8) else emptyList()
        }

    fun selfTest(context: Context) {
        // Exercise the same failure writer without including the supplied private message.
        failure(context, "diagnostic_self_test", IllegalStateException("private-self-test-sentinel"))
        append(context, "diagnostic_self_test\tNone\tprobe")
        check(read(context).none { "private-self-test-sentinel" in it })
        val root = File(context.cacheDir, "learning-diagnostics-self-test").apply { mkdirs() }
        val isolated = object : android.content.ContextWrapper(context) {
            override fun getFilesDir() = root
        }
        try {
            repeat(900) { append(isolated, "diagnostic_self_test\tNone\trotation_probe") }
            check(File(root, "learning-diagnostics.previous.tsv").exists())
            check(root.listFiles()!!.all { it.length() <= LIMIT + 256 })
        } finally {
            root.listFiles()?.forEach { it.delete() }
            root.delete()
        }
    }
}

/** ADB shell can retrieve only sanitized diagnostics, never arbitrary private files. */
class LearningDiagnosticsProvider : ContentProvider() {
    private fun authorize() {
        val uid = Binder.getCallingUid()
        check(uid == 2000 || uid == Process.myUid()) { "Diagnostics caller denied" }
    }
    override fun onCreate() = true
    override fun query(uri: Uri, projection: Array<out String>?, selection: String?,
        selectionArgs: Array<out String>?, sortOrder: String?): MatrixCursor {
        authorize()
        require(uri.path == "/events")
        return MatrixCursor(arrayOf("event")).apply {
            LearningDiagnostics.read(requireNotNull(context)).forEach { addRow(arrayOf(it)) }
        }
    }
    override fun call(method: String, arg: String?, extras: Bundle?): Bundle {
        authorize()
        if (method == "capacity") {
            val file = File(requireNotNull(context).filesDir, "mature-v1/local/words.sync")
            val keys = HashSet<String>()
            val totals = HashMap<String, Long>()
            var deleted = 0
            var records = 0
            if (file.exists()) file.useLines(Charsets.UTF_8) { lines ->
                lines.drop(1).forEach { line ->
                    val fields = line.split('\t')
                    if (fields.size >= 3) {
                        val key = fields[1] + "\t" + fields[2]
                        keys.add(key)
                        records++
                        if (fields[0] == "D") deleted++
                        // Only counters are aggregated; words and readings stay on the device.
                        if (fields[0] == "W" && fields.size >= 7) {
                            totals[key] = (totals[key] ?: 0L) + (fields[6].toLongOrNull() ?: 0L)
                        }
                    }
                }
            }
            val syllables = IntArray(7)
            var singleLong = 0
            keys.forEach { key ->
                val reading = key.substringAfter('\t')
                val count = reading.count { it == '\'' } + 1
                syllables[count.coerceAtMost(6)]++
                if (count > 4 && (totals[key] ?: 0L) <= 1L) singleLong++
            }
            val counts = LongArray(5)
            totals.values.forEach { total ->
                counts[when {
                    total <= 1L -> 0
                    total == 2L -> 1
                    total <= 5L -> 2
                    total <= 20L -> 3
                    else -> 4
                }]++
            }
            // Capacity governance evidence: only row counts, never row content.
            val local = File(requireNotNull(context).filesDir, "mature-v1/local")
            var quarantined = 0
            listOf("words.quarantine-v1", "words.quarantine-v1.1").forEach { name ->
                val file = File(local, name)
                if (file.exists()) quarantined += file.useLines(Charsets.UTF_8) { lines ->
                    lines.count { it.startsWith("W\t") }
                }
            }
            var compactionRuns = 0
            var compactedRows = 0L
            val compaction = File(local, "learning-compaction.tsv")
            if (compaction.exists()) compaction.useLines(Charsets.UTF_8) { lines ->
                lines.forEach { line ->
                    val fields = line.split('\t')
                    if (fields.size >= 2) {
                        compactionRuns++
                        compactedRows += fields[1].toLongOrNull() ?: 0L
                    }
                }
            }
            return Bundle().apply {
                putLong("bytes", file.length())
                putInt("keys", keys.size)
                putInt("deletions", deleted)
                putInt("records", records)
                putInt("maxKeys", 10000)
                putInt("maxBytes", 2097152)
                putString("bySyllables", "1:${syllables[1]},2:${syllables[2]},3:${syllables[3]},4:${syllables[4]},5:${syllables[5]},6+:${syllables[6]}")
                putString("byCount", "1:${counts[0]},2:${counts[1]},3-5:${counts[2]},6-20:${counts[3]},21+:${counts[4]}")
                putInt("singleUseLong", singleLong)
                putInt("quarantined", quarantined)
                putInt("compactionRuns", compactionRuns)
                putLong("compactedRows", compactedRows)
            }
        }
        require(method == "self_test")
        LearningDiagnostics.selfTest(requireNotNull(context))
        return Bundle().apply { putBoolean("persisted", true) }
    }
    override fun getType(uri: Uri): String { authorize(); return "vnd.android.cursor.dir/learning-diagnostics" }
    override fun insert(uri: Uri, values: ContentValues?): Uri? = throw UnsupportedOperationException()
    override fun delete(uri: Uri, selection: String?, selectionArgs: Array<out String>?): Int = throw UnsupportedOperationException()
    override fun update(uri: Uri, values: ContentValues?, selection: String?, selectionArgs: Array<out String>?): Int = throw UnsupportedOperationException()
}
