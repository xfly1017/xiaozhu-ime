package co.heyin.xiaozhu.ime

import android.security.keystore.KeyProperties
import android.security.keystore.KeyProtection
import android.util.Base64
import java.security.KeyStore
import java.security.MessageDigest
import javax.crypto.Cipher
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec
import javax.crypto.spec.SecretKeySpec

/** Account knowledge stays encrypted outside the paired devices. */
internal object ImeKnowledgeCrypto {
    private const val ALIAS = "focus-ime-knowledge-v1"
    private const val PREFIX = "focus-knowledge-v1."
    private val aad = "focus-knowledge-v1".toByteArray(Charsets.US_ASCII)

    private fun store(): KeyStore = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }

    fun hasKey(): Boolean = store().containsAlias(ALIAS)

    fun installKey(encoded: String, knownFingerprint: String?): String {
        val bytes = Base64.decode(encoded, Base64.URL_SAFE or Base64.NO_PADDING or Base64.NO_WRAP)
        require(bytes.size == 32) { "invalid knowledge key" }
        val fingerprint = MessageDigest.getInstance("SHA-256").digest(bytes)
            .joinToString("") { "%02x".format(it) }
        require(knownFingerprint == null || knownFingerprint == fingerprint) {
            "knowledge key differs from existing account key"
        }
        val protection = KeyProtection.Builder(KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
            .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
            .build()
        store().setEntry(ALIAS, KeyStore.SecretKeyEntry(SecretKeySpec(bytes, "AES")), protection)
        bytes.fill(0)
        return fingerprint
    }

    private fun key(): SecretKey = store().getKey(ALIAS, null) as? SecretKey
        ?: error("knowledge key unavailable")

    fun encrypt(plain: String): String = encryptDocument(plain, false)
    fun encryptMature(plain: String): String = encryptDocument(plain, true)
    private fun encryptDocument(plain: String, mature: Boolean): String {
        val cipher = Cipher.getInstance("AES/GCM/NoPadding")
        cipher.init(Cipher.ENCRYPT_MODE, key())
        cipher.updateAAD(if (mature) "focus-mature-v1".toByteArray(Charsets.US_ASCII) else aad)
        val sealed = cipher.doFinal(plain.toByteArray(Charsets.UTF_8))
        return (if (mature) "focus-mature-v1." else PREFIX) + Base64.encodeToString(cipher.iv + sealed,
            Base64.URL_SAFE or Base64.NO_PADDING or Base64.NO_WRAP)
    }

    fun decrypt(blob: String): String = decryptDocument(blob, false)
    fun decryptMature(blob: String): String = decryptDocument(blob, true)
    private fun decryptDocument(blob: String, mature: Boolean): String {
        val prefix = if (mature) "focus-mature-v1." else PREFIX
        require(blob.startsWith(prefix)) { "invalid encrypted format" }
        val data = Base64.decode(blob.removePrefix(prefix),
            Base64.URL_SAFE or Base64.NO_PADDING or Base64.NO_WRAP)
        require(data.size >= 28) { "invalid knowledge payload" }
        val cipher = Cipher.getInstance("AES/GCM/NoPadding")
        cipher.init(Cipher.DECRYPT_MODE, key(), GCMParameterSpec(128, data.copyOfRange(0, 12)))
        cipher.updateAAD(if (mature) "focus-mature-v1".toByteArray(Charsets.US_ASCII) else aad)
        return cipher.doFinal(data, 12, data.size - 12).toString(Charsets.UTF_8)
    }
}
