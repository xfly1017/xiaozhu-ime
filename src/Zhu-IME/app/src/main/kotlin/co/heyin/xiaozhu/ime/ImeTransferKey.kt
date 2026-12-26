package co.heyin.xiaozhu.ime

import android.security.keystore.KeyProperties
import android.security.keystore.KeyProtection
import android.util.Base64
import java.security.KeyStore
import javax.crypto.Mac
import javax.crypto.Cipher
import javax.crypto.SecretKey
import javax.crypto.spec.SecretKeySpec

/** Account key derives a separate LAN transfer authenticator. */
internal object ImeTransferKey {
    private const val ALIAS = "focus-ime-transfer-auth-v1"
    private const val ENCRYPTION_ALIAS = "focus-ime-transfer-encryption-v1"
    private val label = "focus-transfer-auth-v1".toByteArray(Charsets.US_ASCII)
    private val encryptionLabel = "focus-transfer-encryption-v1".toByteArray(Charsets.US_ASCII)

    private fun store(): KeyStore = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }

    fun hasKey(): Boolean = store().containsAlias(ALIAS) && store().containsAlias(ENCRYPTION_ALIAS)

    fun install(encoded: String) {
        val accountKey = Base64.decode(encoded, Base64.URL_SAFE or Base64.NO_PADDING or Base64.NO_WRAP)
        require(accountKey.size == 32)
        try {
            val mac = Mac.getInstance("HmacSHA256")
            mac.init(SecretKeySpec(accountKey, "HmacSHA256"))
            val transferKey = mac.doFinal(label)
            val encryptionKey = mac.doFinal(encryptionLabel)
            try {
                val protection = KeyProtection.Builder(KeyProperties.PURPOSE_SIGN or KeyProperties.PURPOSE_VERIFY)
                    .setDigests(KeyProperties.DIGEST_SHA256).build()
                store().setEntry(ALIAS, KeyStore.SecretKeyEntry(SecretKeySpec(transferKey, "HmacSHA256")), protection)
                val encryptionProtection = KeyProtection.Builder(
                    KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
                    .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                    .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                    .setRandomizedEncryptionRequired(false).build()
                store().setEntry(ENCRYPTION_ALIAS,
                    KeyStore.SecretKeyEntry(SecretKeySpec(encryptionKey, "AES")), encryptionProtection)
            } finally {
                transferKey.fill(0)
                encryptionKey.fill(0)
            }
        } finally {
            accountKey.fill(0)
        }
    }

    fun sign(data: ByteArray): ByteArray {
        val key = store().getKey(ALIAS, null) as? SecretKey ?: error("transfer key unavailable")
        return Mac.getInstance("HmacSHA256").apply { init(key) }.doFinal(data)
    }

    fun decryptor(nonce: ByteArray): Cipher {
        val key = store().getKey(ENCRYPTION_ALIAS, null) as? SecretKey
            ?: error("transfer encryption key unavailable")
        return Cipher.getInstance("AES/GCM/NoPadding").apply {
            init(Cipher.DECRYPT_MODE, key, javax.crypto.spec.GCMParameterSpec(128, nonce))
        }
    }

    fun encryptor(nonce: ByteArray): Cipher {
        val key = store().getKey(ENCRYPTION_ALIAS, null) as? SecretKey
            ?: error("transfer encryption key unavailable")
        return Cipher.getInstance("AES/GCM/NoPadding").apply {
            init(Cipher.ENCRYPT_MODE, key, javax.crypto.spec.GCMParameterSpec(128, nonce))
        }
    }
}
