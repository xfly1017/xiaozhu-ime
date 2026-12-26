package co.heyin.xiaozhu.ime

import android.content.Context
import org.json.JSONArray
import org.json.JSONObject

/** Portable knowledge document. The index is compiled on Android and read by both cores. */
internal object ImeKnowledgeData {
    data class Document(val packs: String, val index: String)

    fun build(context: Context): String {
        val packs = ImeBackup.knowledgePacksSnapshot(context)
        val index = if (JSONArray(packs).length() == 0) "" else {
            val dictionary = context.assets.open("ime/aosp_pinyin.dict.yaml").use { primary ->
                context.assets.open("ime/general_pinyin.dict.yaml").use { supplement ->
                    context.assets.open("ime/shared_pinyin.dict.yaml").use { shared ->
                        PinyinDictionary.load(primary, supplement, shared)
                    }
                }
            }
            KnowledgeLibrary(context, dictionary).run {
                reload()
                coreEntries().toString(Charsets.UTF_8)
            }
        }
        return JSONObject().put("version", 1).put("packs", JSONArray(packs))
            .put("index", index).toString()
    }

    fun parse(text: String): Document {
        val root = JSONObject(text)
        require(root.getInt("version") == 1)
        val packs = root.getJSONArray("packs").toString()
        val index = root.getString("index")
        require(index.toByteArray(Charsets.UTF_8).size <= 16 * 1024 * 1024)
        require(index.lineSequence().all { line ->
            line.isEmpty() || line.split('\t').let { parts ->
                parts.size == 2 && parts[0].isNotBlank() &&
                    parts[1].isNotEmpty() && parts[1].all { it in 'a'..'z' }
            }
        })
        return Document(packs, index)
    }
}
