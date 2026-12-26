package co.heyin.xiaozhu.ime

import android.content.Context
import android.database.sqlite.SQLiteDatabase
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import android.util.Log
import java.io.File
import java.security.KeyStore
import java.util.concurrent.Executors
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.Mac
import javax.crypto.SecretKey

internal object RimeOutbox {
    private val worker = Executors.newSingleThreadExecutor()
    private val syllables = Regex("[a-z]{1,8}( [a-z]{1,8})*")

    fun enqueue(context: Context, receipt: String) {
        val fields = receipt.split('\t')
        if (fields.size != 2) return
        val word = fields[0]
        val reading = fields[1].replace('\'', ' ').trim().replace(Regex(" +"), " ")
        if (word.length !in 1..64 || word.any { it !in '\u3400'..'\u4dbf' && it !in '\u4e00'..'\u9fff' } ||
            !syllables.matches(reading) || reading.count { it == ' ' } + 1 != word.length) return
        worker.execute {
            try {
                if (ImeSync.hasAccount(context)) {
                    if(word.length>=2) RimeAccount.remember(context,"$word\t$reading")
                }
                else store(context, "$word\t$reading".toByteArray(Charsets.UTF_8))
            } catch (e: Exception) {
                Log.w("RimeOutbox", "Local write failed: ${e.javaClass.simpleName}")
            }
        }
    }

    private fun key(algorithm: String): SecretKey {
        val alias = "trial.rime.unpaired.v1.$algorithm"
        val keys = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        (keys.getKey(alias, null) as? SecretKey)?.let { return it }
        val aes = algorithm == "AES"
        val purpose = if (aes) KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT
                      else KeyProperties.PURPOSE_SIGN
        val spec = KeyGenParameterSpec.Builder(alias, purpose).setKeySize(256)
        if (aes) spec.setBlockModes(KeyProperties.BLOCK_MODE_GCM)
            .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
        else spec.setDigests(KeyProperties.DIGEST_SHA256)
        return KeyGenerator.getInstance(algorithm, "AndroidKeyStore").run {
            init(spec.build())
            generateKey()
        }
    }

    private fun store(context: Context, plain: ByteArray) {
        val mac = Mac.getInstance("HmacSHA256").apply { init(key("HmacSHA256")) }
        val id = Base64.encodeToString(mac.doFinal(plain), Base64.NO_WRAP)
        val cipher = Cipher.getInstance("AES/GCM/NoPadding")
        cipher.init(Cipher.ENCRYPT_MODE, key("AES"))
        cipher.updateAAD(id.toByteArray(Charsets.UTF_8))
        val sealed = cipher.iv + cipher.doFinal(plain)
        val file = File(context.noBackupFilesDir, "rime-unpaired-v1.sqlite")
        SQLiteDatabase.openOrCreateDatabase(file, null).use { db ->
            db.execSQL("CREATE TABLE IF NOT EXISTS learned(id TEXT PRIMARY KEY, sealed BLOB NOT NULL)")
            db.execSQL("INSERT OR IGNORE INTO learned SELECT ?,? WHERE (SELECT count(*) FROM learned)<10000",
                arrayOf(id, sealed))
        }
    }
}
