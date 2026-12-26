package co.heyin.xiaozhu.ime

import android.content.Context
import co.heyin.xiaozhu.ime.ImeBackup
import com.doubao.ime.app.KnowledgeIndex
import com.doubao.ime.app.KnowledgeParser

/** Uses only enabled packs imported into the same app's private storage. */
class KnowledgeLibrary(
    private val context: Context,
    private val dictionary: PinyinDictionary,
) {
    private var sources: List<ImeBackup.KnowledgePack> = emptyList()
    @Volatile private var indexes: List<KnowledgeIndex> = emptyList()
    private var snapshot: String? = null

    fun reload(): Boolean {
        val current = ImeBackup.knowledgePacksSnapshot(context)
        if (current == snapshot) return false
        val saved = runCatching { ImeBackup.enabledKnowledgePacks(context, current) }.getOrElse {
            val changed = sources.isNotEmpty()
            sources = emptyList()
            indexes = emptyList()
            snapshot = current
            return changed
        }
        snapshot = current
        if (saved == sources) return false
        val rebuilt = runCatching {
            val readings = dictionary.characterReadings()
            saved.map { pack -> KnowledgeIndex(KnowledgeParser.parse(pack.source), readings) }
        }
        indexes = rebuilt.getOrElse { emptyList() }
        sources = if (rebuilt.isSuccess) saved else emptyList()
        return true
    }

    fun lookup(raw: String): List<KnowledgeParser.Entry> =
        indexes.flatMap { it.lookup(raw) }.distinctBy { it.name }

    fun coreEntries(): ByteArray = indexes.asSequence()
        .flatMap { it.spellings().asSequence() }
        .mapNotNull { parts ->
            val word = parts[0]
            val code = parts[1]
            if (word.isBlank() || word.any { it == '\t' || it == '\n' || it == '\r' } ||
                code.any { it !in 'a'..'z' }) null else "$word\t$code\n"
        }
        .joinToString("")
        .toByteArray(Charsets.UTF_8)
}
