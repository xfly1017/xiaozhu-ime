package co.heyin.xiaozhu

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import org.json.JSONObject
import java.io.File
import java.util.UUID

internal object ImeFavoriteFiles {
    private const val MAX_BYTES = 100L * 1024 * 1024

    data class Saved(val id: String, val name: String, val mime: String, val size: Long)

    private fun directory(context: Context) = File(context.filesDir, "ime-favorites").apply {
        check(isDirectory || mkdirs()) { "无法创建收藏目录" }
    }

    fun file(context: Context, id: String): File {
        require(id.matches(Regex("[a-f0-9]{32}"))) { "无效的收藏编号" }
        return File(directory(context), id)
    }

    fun get(context: Context, id: String): Saved? {
        val target = file(context, id)
        if (!target.isFile) return null
        val prefs = context.getSharedPreferences("ime_favorite_files", Context.MODE_PRIVATE)
        return Saved(id, prefs.getString("$id.name", id) ?: id,
            prefs.getString("$id.mime", "application/octet-stream") ?: "application/octet-stream",
            target.length())
    }

    fun save(context: Context, source: Uri, suppliedMime: String?): Saved {
        require(source.scheme == "content") { "只接收可授权的文件" }
        var name = source.lastPathSegment ?: "收藏文件"
        runCatching {
            context.contentResolver.query(source, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use {
                if (it.moveToFirst()) name = it.getString(0) ?: name
            }
        }
        name = name.replace('/', '_').replace('\\', '_').take(160).ifBlank { "收藏文件" }
        val mime = suppliedMime?.takeUnless { it == "*/*" }
            ?: context.contentResolver.getType(source) ?: "application/octet-stream"
        val id = UUID.randomUUID().toString().replace("-", "")
        val target = file(context, id)
        try {
            val input = context.contentResolver.openInputStream(source) ?: error("无法读取文件")
            input.use { stream ->
                target.outputStream().use { output ->
                    val buffer = ByteArray(8192)
                    var count = 0L
                    while (true) {
                        val read = stream.read(buffer)
                        if (read < 0) break
                        count += read
                        require(count <= MAX_BYTES) { "文件超过 100 MB" }
                        output.write(buffer, 0, read)
                    }
                }
            }
            context.getSharedPreferences("ime_favorite_files", Context.MODE_PRIVATE).edit()
                .putString("$id.name", name).putString("$id.mime", mime).apply()
            return Saved(id, name, mime, target.length())
        } catch (error: Exception) {
            target.delete()
            throw error
        }
    }

    fun attachment(id: String) = JSONObject().put("imeFavoriteFileId", id).toString()

    fun idFromAttachment(raw: String?): String? = runCatching {
        raw?.let { JSONObject(it).optString("imeFavoriteFileId").takeIf(String::isNotBlank) }
    }.getOrNull()
}
