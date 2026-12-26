package co.heyin.xiaozhu

import android.content.ContentProvider
import android.content.ContentValues
import android.database.Cursor
import android.database.MatrixCursor
import android.net.Uri
import android.os.ParcelFileDescriptor
import android.provider.OpenableColumns
import java.io.FileNotFoundException

/** Exposes only a granted favorite file URI to the target editor. */
class ImeFavoritesProvider : ContentProvider() {
    private val app get() = requireNotNull(context)

    override fun onCreate() = true

    override fun query(uri: Uri, projection: Array<out String>?, selection: String?,
        selectionArgs: Array<out String>?, sortOrder: String?): Cursor {
        val file = resolve(uri)
        val columns = projection ?: arrayOf(OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE)
        return MatrixCursor(columns).apply {
            addRow(columns.map { column ->
                val value: Any? = when (column) {
                    OpenableColumns.DISPLAY_NAME -> file.name
                    OpenableColumns.SIZE -> file.size
                    else -> null
                }
                value
            }.toTypedArray())
        }
    }

    override fun getType(uri: Uri): String? =
        uri.pathSegments.takeIf { it.size == 2 && it[0] == "file" }
            ?.let { ImeFavoriteFiles.get(app, it[1])?.mime }

    override fun openFile(uri: Uri, mode: String): ParcelFileDescriptor {
        if (mode != "r") throw FileNotFoundException("Read only")
        val file = resolve(uri)
        return ParcelFileDescriptor.open(
            ImeFavoriteFiles.file(app, file.id), ParcelFileDescriptor.MODE_READ_ONLY)
    }

    private fun resolve(uri: Uri): ImeFavoriteFiles.Saved {
        if (uri.authority != "${app.packageName}.imefavorites" ||
            uri.pathSegments.size != 2 || uri.pathSegments[0] != "file") {
            throw FileNotFoundException("Invalid file URI")
        }
        return ImeFavoriteFiles.get(app, uri.pathSegments[1])
            ?: throw FileNotFoundException("File missing")
    }

    override fun insert(uri: Uri, values: ContentValues?): Uri =
        throw UnsupportedOperationException()
    override fun delete(uri: Uri, selection: String?, selectionArgs: Array<out String>?) =
        throw UnsupportedOperationException()
    override fun update(uri: Uri, values: ContentValues?, selection: String?,
        selectionArgs: Array<out String>?) = throw UnsupportedOperationException()
}
