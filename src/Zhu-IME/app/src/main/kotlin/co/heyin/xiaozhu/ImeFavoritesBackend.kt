package co.heyin.xiaozhu

import android.content.Context
import android.content.Intent
import android.net.Uri
import com.doubao.ime.app.ZhuFavoritesClient
import org.json.JSONArray
import org.json.JSONObject

internal class ImeFavoritesBackend : ZhuFavoritesClient.Backend {
    private fun prefs(context: Context) = context.getSharedPreferences("ime_favorites", Context.MODE_PRIVATE)
    private fun data(context: Context): JSONArray = runCatching {
        JSONArray(prefs(context).getString("items", "[]"))
    }.getOrDefault(JSONArray())

    override fun categories(context: Context) = listOf(ZhuFavoritesClient.Category("", "全部"))

    override fun items(context: Context): List<ZhuFavoritesClient.Item> {
        val array = data(context)
        return (0 until array.length()).mapNotNull { index ->
            val item = array.optJSONObject(index) ?: return@mapNotNull null
            ZhuFavoritesClient.Item(
                item.optString("id"), item.optString("title"), item.optString("text"), "",
                "text", "", null,
            )
        }
    }

    override fun addText(context: Context, text: String) {
        val value = text.trim()
        require(value.isNotEmpty() && value.length <= 100000) { "Invalid favorite text" }
        val array = data(context)
        array.put(JSONObject().put("id", java.util.UUID.randomUUID().toString())
            .put("title", value.take(40)).put("text", value))
        check(prefs(context).edit().putString("items", array.toString()).commit())
    }

    override fun grantWechat(context: Context, fileUri: Uri) {
        require(fileUri.authority == "${context.packageName}.imefavorites")
        val id = fileUri.pathSegments.getOrNull(1) ?: error("Missing file")
        requireNotNull(ImeFavoriteFiles.get(context, id))
        context.grantUriPermission("com.tencent.mm", fileUri, Intent.FLAG_GRANT_READ_URI_PERMISSION)
    }
}
