package co.heyin.xiaozhu.ime

import java.io.Closeable
import java.io.File
import android.util.AtomicFile

/** Android bridge to the same candidate and learning core used by Windows. */
class SharedInputCore private constructor(private var handle: Long) : Closeable {
    private var importedAccountSnapshot: String? = null
    private var importedLocalSnapshot: String? = null
    private var feedbackFile: AtomicFile? = null
    private var correctionFile: AtomicFile? = null
    companion object {
        init { System.loadLibrary("zhu_ime_core") }

        fun load(primary: ByteArray, supplement: ByteArray, shared: ByteArray): SharedInputCore? {
            val core = SharedInputCore(0)
            core.handle = core.nativeCreate(primary, supplement, shared)
            return core.takeIf { it.handle != 0L }
        }
    }

    @Synchronized
    fun loadContextModel(data: ByteArray): Boolean = handle != 0L && nativeLoadContextModel(handle, data)

    @Synchronized
    fun candidates(raw: String, limit: Int = Int.MAX_VALUE, context: String = "", characters: Boolean = false, nineKey: Boolean = true): List<PinyinDictionary.Candidate> {
        if (handle == 0L) return emptyList()
        val values = nativeQuery(handle, raw, if (characters) 512 else limit, context, characters, nineKey)
        return values.asList().chunked(3).mapNotNull { item ->
            if (item.size == 3) PinyinDictionary.Candidate(item[0], item[1], item[2]) else null
        }
    }

    @Synchronized
    fun configureCorrections(file: File) {
        correctionFile = AtomicFile(file)
        if (handle != 0L && file.exists() && file.length() <= 32768) {
            runCatching { nativeImportCorrections(handle, correctionFile!!.openRead().bufferedReader(Charsets.UTF_8).use { it.readText() }) }
        }
    }

    @Synchronized
    fun configureFeedback(file: File) {
        feedbackFile = AtomicFile(file)
        if (handle != 0L && file.exists() && file.length() <= 262144)
            runCatching { nativeImportFeedback(handle, feedbackFile!!.openRead().bufferedReader(Charsets.UTF_8).use { it.readText() }) }
    }

    @Synchronized
    fun recordCandidateChoice(raw: String, chosen: String, skipped: List<String>) {
        if (handle == 0L) return
        val data = nativeFeedback(handle, raw, chosen, skipped.toTypedArray()) ?: return
        val file = feedbackFile ?: return
        var stream: java.io.FileOutputStream? = null
        try {
            stream = file.startWrite()
            stream.write(data.toByteArray(Charsets.UTF_8))
            file.finishWrite(stream)
        } catch (_: java.io.IOException) { stream?.let { file.failWrite(it) } }
    }

    private external fun nativeFeedback(value: Long, raw: String, chosen: String, skipped: Array<String>): String?
    private external fun nativeImportFeedback(value: Long, snapshot: String): Boolean

    @Synchronized
    fun correctionBackspace(before: String, after: String) {
        if (handle != 0L) nativeCorrectionBackspace(handle, before, after)
    }

    @Synchronized
    fun resetCorrection() { if (handle != 0L) nativeCorrectionReset(handle) }

    @Synchronized
    fun confirmCorrection(code: String, word: String) {
        if (handle == 0L || !nativeCorrectionConfirm(handle, code, word)) return
        val file = correctionFile ?: return
        val data = nativeExportCorrections(handle).toByteArray(Charsets.UTF_8)
        var stream: java.io.FileOutputStream? = null
        try {
            stream = file.startWrite()
            stream.write(data)
            file.finishWrite(stream)
        } catch (_: java.io.IOException) { stream?.let { file.failWrite(it) } }
    }

    @Synchronized
    fun setKnowledge(entries: ByteArray): Boolean =
        handle != 0L && nativeSetKnowledge(handle, entries)

    @Synchronized
    fun preedit(raw: String): String? =
        if (handle != 0L) nativePreedit(handle, raw) else null

    @Synchronized
    fun segments(raw: String): List<Pair<String, String>>? =
        if (handle != 0L) nativeSegments(handle, raw).asList().chunked(2)
            .mapNotNull { if (it.size == 2) it[0] to it[1] else null } else null

    @Synchronized
    fun mergeSelectionCount(word: String, count: Int) {
        if (handle != 0L) nativeMergeSelectionCount(handle, word, count)
    }

    @Synchronized
    fun recordSelection(word: String) {
        if (word.codePointCount(0, word.length) !in 2..32 ||
            !word.codePoints().anyMatch { it in 0x3400..0x9fff }) return
        if (handle != 0L) nativeRecordSelection(handle, word)
    }

    @Synchronized
    fun importAccountLearning(snapshot: String?): Boolean {
        if (handle != 0L && snapshot != null && snapshot != importedAccountSnapshot &&
            nativeImportLearning(handle, snapshot)) {
            importedAccountSnapshot = snapshot
            return true
        }
        return false
    }

    @Synchronized
    fun importLocalLearning(snapshot: String): Boolean {
        if (handle != 0L && snapshot != importedLocalSnapshot &&
            nativeImportLearning(handle, snapshot)) {
            importedLocalSnapshot = snapshot
            return true
        }
        return false
    }

    @Synchronized
    override fun close() {
        if (handle != 0L) nativeDestroy(handle)
        handle = 0L
    }

    private external fun nativeCreate(primary: ByteArray, supplement: ByteArray, shared: ByteArray): Long
    private external fun nativeLoadContextModel(value: Long, data: ByteArray): Boolean
    private external fun nativeDestroy(value: Long)
    private external fun nativeQuery(value: Long, raw: String, limit: Int, context: String, characters: Boolean, nineKey: Boolean): Array<String>
    private external fun nativeCorrectionBackspace(value: Long, before: String, after: String)
    private external fun nativeCorrectionReset(value: Long)
    private external fun nativeCorrectionConfirm(value: Long, code: String, word: String): Boolean
    private external fun nativeImportCorrections(value: Long, snapshot: String): Boolean
    private external fun nativeExportCorrections(value: Long): String
    private external fun nativeSetKnowledge(value: Long, entries: ByteArray): Boolean
    private external fun nativePreedit(value: Long, raw: String): String?
    private external fun nativeSegments(value: Long, raw: String): Array<String>
    private external fun nativeMergeSelectionCount(value: Long, word: String, count: Int)
    private external fun nativeRecordSelection(value: Long, word: String)
    private external fun nativeImportLearning(value: Long, snapshot: String): Boolean
}
