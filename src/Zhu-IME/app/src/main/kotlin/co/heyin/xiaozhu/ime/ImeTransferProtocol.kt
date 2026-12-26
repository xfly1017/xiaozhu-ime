package co.heyin.xiaozhu.ime

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import android.util.Base64
import java.io.DataInputStream
import java.io.DataOutputStream
import java.io.File
import java.net.Socket
import java.security.MessageDigest
import java.security.SecureRandom

internal object ImeTransferProtocol {
    private const val MAGIC = "FOCUS-TRANSFER-1"
    private const val MAX_BYTES = 2L * 1024 * 1024 * 1024
    private const val CHUNK = 64 * 1024
    private val flags = Base64.URL_SAFE or Base64.NO_WRAP or Base64.NO_PADDING

    fun folder(context: Context): File = File(context.filesDir, "quick_transfer").apply {
        check(isDirectory || mkdirs())
    }

    fun files(context: Context): List<File> = folder(context).listFiles()
        ?.filter { it.isFile && !it.name.endsWith(".part") }
        ?.sortedBy { it.name.lowercase() } ?: emptyList()

    private fun safeName(name: String): Boolean = name.length in 1..200 && name != "." &&
        name != ".." && name.none { it == '/' || it == '\\' || it.code < 32 || it.code == 127 }

    private fun target(folder: File, name: String): File {
        val dot = name.lastIndexOf('.')
        val stem = if (dot > 0) name.substring(0, dot) else name
        val extension = if (dot > 0) name.substring(dot) else ""
        var destination = File(folder, name)
        var suffix = 1
        while (destination.exists() && suffix < 1000) {
            destination = File(folder, "$stem ($suffix)$extension")
            suffix++
        }
        check(!destination.exists())
        return destination
    }

    fun importFile(context: Context, uri: Uri): File {
        val name = context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME),
            null, null, null)?.use { cursor ->
            if (cursor.moveToFirst()) cursor.getString(0) else null
        } ?: uri.lastPathSegment ?: error("file name unavailable")
        require(safeName(name))
        val folder = folder(context)
        val temp = File.createTempFile("incoming-", ".part", folder)
        try {
            context.contentResolver.openInputStream(uri)?.use { source ->
                temp.outputStream().use { destination ->
                    val buffer = ByteArray(CHUNK)
                    var copied = 0L
                    while (true) {
                        val count = source.read(buffer)
                        if (count < 0) break
                        copied += count
                        require(copied <= MAX_BYTES) { "file is too large" }
                        destination.write(buffer, 0, count)
                    }
                }
            } ?: error("file cannot be opened")
            require(temp.length() in 1..MAX_BYTES)
            val result = target(folder, name)
            check(temp.renameTo(result))
            return result
        } finally {
            temp.delete()
        }
    }

    private fun encoded(bytes: ByteArray): String = Base64.encodeToString(bytes, flags)

    private fun header(device: String, name: String, size: Long, hash: String, nonce: String): ByteArray =
        "focus-transfer-v1\n$device\n$name\n$size\n$hash\n$nonce".toByteArray(Charsets.UTF_8)

    private fun counter(index: Int): ByteArray = byteArrayOf(
        (index ushr 24).toByte(), (index ushr 16).toByte(),
        (index ushr 8).toByte(), index.toByte())

    fun receive(context: Context, socket: Socket,
                confirm: (String, String, Long) -> Boolean = { _, _, _ -> true }): File {
        require(ImeTransferKey.hasKey())
        socket.soTimeout = 60_000
        val input = DataInputStream(socket.getInputStream())
        val output = DataOutputStream(socket.getOutputStream())
        require(input.readUTF() == MAGIC)
        val device = input.readUTF()
        val name = input.readUTF()
        val size = input.readLong()
        val hash = input.readUTF()
        val nonceText = input.readUTF()
        val proofText = input.readUTF()
        require(device.matches(Regex("[A-Za-z0-9_-]{16,80}")) && safeName(name))
        require(size in 1..MAX_BYTES && hash.matches(Regex("[0-9a-f]{64}")))
        require(nonceText.matches(Regex("[A-Za-z0-9_-]{11}")) &&
            proofText.matches(Regex("[A-Za-z0-9_-]{43}")))
        val nonce = Base64.decode(nonceText, flags)
        val proof = Base64.decode(proofText, flags)
        require(nonce.size == 8 && proof.size == 32)
        val header = header(device, name, size, hash, nonceText)
        require(MessageDigest.isEqual(ImeTransferKey.sign(header), proof))
        if (!confirm(device, name, size)) {
            output.writeUTF("REJECTED")
            output.flush()
            throw SecurityException("receiver declined the file")
        }
        output.writeUTF("READY")
        output.flush()
        val folder = folder(context)
        val temp = File.createTempFile("incoming-", ".part", folder)
        try {
            val digest = MessageDigest.getInstance("SHA-256")
            temp.outputStream().use { destination ->
                var remaining = size
                var index = 0
                while (remaining > 0) {
                    val length = minOf(CHUNK.toLong(), remaining).toInt()
                    val sealed = ByteArray(length + 16)
                    input.readFully(sealed)
                    val counter = counter(index)
                    val cipher = ImeTransferKey.decryptor(nonce + counter)
                    cipher.updateAAD(header + counter)
                    val plain = cipher.doFinal(sealed)
                    require(plain.size == length)
                    destination.write(plain)
                    digest.update(plain)
                    remaining -= length
                    index++
                }
            }
            require(digest.digest().joinToString("") { "%02x".format(it) } == hash)
            val result = target(folder, name)
            check(temp.renameTo(result))
            val receipt = encoded(ImeTransferKey.sign(
                "OK\n$nonceText\n$hash".toByteArray(Charsets.UTF_8)))
            output.writeUTF("OK:$receipt")
            output.flush()
            return result
        } finally {
            temp.delete()
        }
    }

    fun send(context: Context, host: String, port: Int, source: File): String {
        require(ImeTransferKey.hasKey() && source.parentFile == folder(context) && source.isFile)
        require(safeName(source.name) && source.length() in 1..MAX_BYTES)
        val device = context.getSharedPreferences("ime_sync", Context.MODE_PRIVATE)
            .getString("deviceId", null) ?: error("device is not linked")
        require(device.matches(Regex("[A-Za-z0-9_-]{16,80}")))
        val digest = MessageDigest.getInstance("SHA-256")
        source.inputStream().use { input ->
            val buffer = ByteArray(CHUNK)
            while (true) {
                val count = input.read(buffer)
                if (count < 0) break
                digest.update(buffer, 0, count)
            }
        }
        val hash = digest.digest().joinToString("") { "%02x".format(it) }
        val nonce = ByteArray(8).also(SecureRandom()::nextBytes)
        val nonceText = encoded(nonce)
        val header = header(device, source.name, source.length(), hash, nonceText)
        Socket().use { socket ->
            socket.connect(java.net.InetSocketAddress(host, port), 10_000)
            socket.soTimeout = 60_000
            val input = DataInputStream(socket.getInputStream())
            val output = DataOutputStream(socket.getOutputStream())
            output.writeUTF(MAGIC)
            output.writeUTF(device)
            output.writeUTF(source.name)
            output.writeLong(source.length())
            output.writeUTF(hash)
            output.writeUTF(nonceText)
            output.writeUTF(encoded(ImeTransferKey.sign(header)))
            output.flush()
            check(input.readUTF() == "READY")
            source.inputStream().use { file ->
                val buffer = ByteArray(CHUNK)
                var index = 0
                while (true) {
                    val count = file.read(buffer)
                    if (count < 0) break
                    val counter = counter(index)
                    val cipher = ImeTransferKey.encryptor(nonce + counter)
                    cipher.updateAAD(header + counter)
                    output.write(cipher.doFinal(buffer, 0, count))
                    index++
                }
            }
            output.flush()
            val receipt = encoded(ImeTransferKey.sign(
                "OK\n$nonceText\n$hash".toByteArray(Charsets.UTF_8)))
            check(input.readUTF() == "OK:$receipt")
        }
        return hash
    }
}
