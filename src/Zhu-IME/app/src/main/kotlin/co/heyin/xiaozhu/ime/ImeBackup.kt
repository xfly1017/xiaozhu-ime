package co.heyin.xiaozhu.ime

import android.content.Context
import org.json.JSONArray
import org.json.JSONObject

/**
 * Portable backup matching the old standalone IME format `zhu-ime-complete-backup`.
 * Export from the old package without uninstalling it, then import here.
 * This does not read another app's private data and does not wipe the old package.
 */
object ImeBackup {
    const val FORMAT = "zhu-ime-complete-backup"
    private const val PHRASES = "ime_imported_phrases"
    private const val PACKS = "ime_imported_packs"
    private const val LEARNING = "adaptive_phrases"

    data class Preview(
        val learningKeys: Int,
        val packs: Int,
        val phrases: Int,
        val root: JSONObject,
    )

    data class Status(
        val learningKeys: Int,
        val packs: Int,
        val phrases: Int,
    )

    data class KnowledgePack(val id: String, val name: String, val source: String)
    data class KnowledgePackState(val id: String, val name: String, val enabled: Boolean)

    fun preview(text: String): Preview {
        val root = JSONObject(text)
        if (root.optString("format") != FORMAT || root.optInt("version") != 1) {
            throw IllegalArgumentException("备份格式或版本不匹配")
        }
        val learning = root.getJSONObject("learning")
        var learningKeys = 0
        val keys = learning.keys()
        while (keys.hasNext()) {
            val key = keys.next()
            when {
                key.matches(Regex("value_[2-9]{4,}")) -> {
                    val value = learning.getString(key)
                    require(value.isNotEmpty() && value.length <= 32) { "学习记录无效" }
                    learningKeys++
                }
                key.matches(Regex("count_[2-9]{4,}")) -> {
                    val count = learning.getInt(key)
                    require(count in 0..2) { "学习次数无效" }
                }
                key.startsWith("selected_") -> {
                    val word = key.removePrefix("selected_")
                    require(word.codePointCount(0, word.length) in 2..32 &&
                        word.codePoints().anyMatch { it in 0x3400..0x9fff } &&
                        learning.getInt(key) in 0..20) { "选词记录无效" }
                    learningKeys++
                }
                else -> throw IllegalArgumentException("未知学习字段")
            }
        }
        val packs = root.getJSONArray("packs")
        require(packs.length() <= 1000) { "词库数量过多" }
        val packIds = HashSet<String>()
        for (index in 0 until packs.length()) {
            val pack = packs.getJSONObject(index)
            val id = pack.getString("id")
            val source = pack.getString("source")
            require(id.matches(Regex("[a-z0-9][a-z0-9-]{0,79}"))) { "词库字段无效" }
            require(packIds.add(id)) { "词库编号重复" }
            require(pack.getString("name").isNotBlank()) { "词库字段无效" }
            require(source.isNotBlank() && source.length <= 100000) { "词库字段无效" }
        }
        val phrases = phraseTexts(root.optJSONObject("phrases") ?: JSONObject())
        return Preview(learningKeys, packs.length(), phrases.size, root)
    }

    fun apply(context: Context, preview: Preview) {
        val learning = preview.root.getJSONObject("learning")
        val editor = context.getSharedPreferences(LEARNING, Context.MODE_PRIVATE).edit()
        val keys = learning.keys()
        while (keys.hasNext()) {
            val key = keys.next()
            if (key.startsWith("value_")) editor.putString(key, learning.getString(key))
            else editor.putInt(key, learning.getInt(key))
        }
        check(editor.commit()) { "学习记录保存失败" }

        val packs = preview.root.getJSONArray("packs")
        check(context.getSharedPreferences(PACKS, Context.MODE_PRIVATE).edit()
            .putString("packs", packs.toString())
            .commit()) { "词库保存失败" }

        val phrases = JSONArray()
        for (text in phraseTexts(preview.root.optJSONObject("phrases") ?: JSONObject())) {
            phrases.put(text)
        }
        check(context.getSharedPreferences(PHRASES, Context.MODE_PRIVATE).edit()
            .putString("phrases", phrases.toString())
            .commit()) { "短语保存失败" }
        ImeSync.schedule(context)
    }

    fun export(context: Context): JSONObject {
        val learning = JSONObject()
        val prefs = context.getSharedPreferences(LEARNING, Context.MODE_PRIVATE).all
        for ((key, value) in prefs) {
            when (value) {
                is String -> learning.put(key, value)
                is Int -> learning.put(key, value)
            }
        }
        val packs = JSONArray(
            context.getSharedPreferences(PACKS, Context.MODE_PRIVATE).getString("packs", "[]"),
        )
        val phrases = JSONArray(
            context.getSharedPreferences(PHRASES, Context.MODE_PRIVATE).getString("phrases", "[]"),
        )
        val phraseObject = JSONObject().put("texts", phrases)
        return JSONObject()
            .put("format", FORMAT)
            .put("version", 1)
            .put("phrases", phraseObject)
            .put("learning", learning)
            .put("packs", packs)
    }

    fun status(context: Context): Status {
        val learning = context.getSharedPreferences(LEARNING, Context.MODE_PRIVATE).all
        val learningKeys = learning.keys.count { it.startsWith("value_") }
        val packs = JSONArray(
            context.getSharedPreferences(PACKS, Context.MODE_PRIVATE).getString("packs", "[]"),
        )
        val phrases = JSONArray(
            context.getSharedPreferences(PHRASES, Context.MODE_PRIVATE).getString("phrases", "[]"),
        )
        return Status(learningKeys, packs.length(), phrases.length())
    }

    fun packNames(context: Context): List<String> {
        val packs = JSONArray(
            context.getSharedPreferences(PACKS, Context.MODE_PRIVATE).getString("packs", "[]"),
        )
        return (0 until packs.length()).mapNotNull { index ->
            packs.optJSONObject(index)?.optString("name")?.takeIf { it.isNotBlank() }
        }
    }

    fun knowledgePackStates(context: Context): List<KnowledgePackState> {
        val packs = JSONArray(
            context.getSharedPreferences(PACKS, Context.MODE_PRIVATE).getString("packs", "[]"),
        )
        return (0 until packs.length()).mapNotNull { index ->
            val pack = packs.optJSONObject(index) ?: return@mapNotNull null
            val id = pack.optString("id")
            val name = pack.optString("name")
            if (id.isBlank() || name.isBlank()) return@mapNotNull null
            KnowledgePackState(id, name, pack.optBoolean("enabled", true))
        }
    }

    fun setKnowledgePackEnabled(context: Context, id: String, enabled: Boolean) {
        val prefs = context.getSharedPreferences(PACKS, Context.MODE_PRIVATE)
        val packs = JSONArray(prefs.getString("packs", "[]"))
        var found = false
        for (index in 0 until packs.length()) {
            val pack = packs.optJSONObject(index) ?: continue
            if (pack.optString("id") == id) {
                pack.put("enabled", enabled)
                found = true
                break
            }
        }
        require(found) { "词库不存在" }
        check(prefs.edit().putString("packs", packs.toString()).commit()) { "词库状态保存失败" }
        ImeSync.schedule(context)
    }

    fun replaceKnowledgePacks(context: Context, text: String) {
        val packs = JSONArray(text)
        preview(JSONObject().put("format", FORMAT).put("version", 1)
            .put("learning", JSONObject()).put("packs", packs)
            .put("phrases", JSONObject().put("texts", JSONArray())).toString())
        check(context.getSharedPreferences(PACKS, Context.MODE_PRIVATE).edit()
            .putString("packs", packs.toString()).commit()) { "词库保存失败" }
    }

    fun knowledgePacksSnapshot(context: Context): String =
        context.getSharedPreferences(PACKS, Context.MODE_PRIVATE).getString("packs", "[]") ?: "[]"

    fun enabledKnowledgePacks(context: Context, snapshot: String = knowledgePacksSnapshot(context)): List<KnowledgePack> {
        val packs = JSONArray(snapshot)
        return (0 until packs.length()).mapNotNull { index ->
            val pack = packs.optJSONObject(index) ?: return@mapNotNull null
            if (!pack.optBoolean("enabled", true)) return@mapNotNull null
            val source = pack.optString("source")
            if (source.isBlank()) return@mapNotNull null
            KnowledgePack(pack.optString("id"), pack.optString("name"), source)
        }
    }

    fun phrases(context: Context): List<String> {
        val array = JSONArray(
            context.getSharedPreferences(PHRASES, Context.MODE_PRIVATE).getString("phrases", "[]"),
        )
        return (0 until array.length()).map { array.getString(it) }
    }

    internal fun phraseTexts(phrases: JSONObject): List<String> {
        val result = ArrayList<String>()
        fun take(value: String) {
            val text = value.trim()
            if (text.isNotEmpty() && text.length <= 100000) result.add(text)
        }
        val texts = phrases.optJSONArray("texts")
        if (texts != null) {
            for (index in 0 until texts.length()) take(texts.optString(index))
            return result
        }
        val items = phrases.optJSONArray("items")
            ?: phrases.optJSONArray("records")
            ?: phrases.optJSONArray("phrases")
        if (items != null) {
            for (index in 0 until items.length()) {
                val item = items.optJSONObject(index) ?: continue
                val text = sequenceOf("text", "content", "phrase", "value", "body")
                    .map { item.optString(it) }
                    .firstOrNull { it.isNotBlank() }
                    ?: continue
                take(text)
            }
        }
        return result
    }
}
