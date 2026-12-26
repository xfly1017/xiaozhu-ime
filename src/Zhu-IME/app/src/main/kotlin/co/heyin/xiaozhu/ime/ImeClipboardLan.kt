package co.heyin.xiaozhu.ime

import org.json.JSONObject
import java.io.DataInputStream
import java.io.DataOutputStream
import java.net.InetSocketAddress
import java.net.ServerSocket
import java.net.Socket
import java.security.MessageDigest

internal class ImeClipboardLan(private val accept: (JSONObject) -> Boolean) {
    @Volatile private var server: ServerSocket? = null
    @Volatile private var running = false
    private fun proof(label: String, bytes: ByteArray) =
        ImeTransferKey.sign(label.toByteArray(Charsets.US_ASCII) + bytes)

    fun start() {
        running = true
        Thread({ runCatching {
            ServerSocket(18771).use { listener ->
                server = listener
                while (running) {
                    listener.accept().use { connection -> runCatching {
                        connection.soTimeout = 2000
                        val input = DataInputStream(connection.getInputStream())
                        val size = input.readInt()
                        require(size in 1..62000)
                        val bytes = ByteArray(size).also(input::readFully)
                        val signature = ByteArray(32).also(input::readFully)
                        require(MessageDigest.isEqual(signature, proof("focus-clipboard-lan-v1\n", bytes)))
                        val data = JSONObject(bytes.toString(Charsets.UTF_8))
                        require(data.getInt("v") == 1)
                        require(kotlin.math.abs(System.currentTimeMillis() / 1000 - data.getLong("created")) <= 120)
                        require(accept(data.getJSONObject("message")))
                        connection.getOutputStream().write(proof("focus-clipboard-ack-v1\n", signature))
                    } }
                }
            }
        } }, "focus-clipboard-lan").start()
    }

    fun stop() { running = false; server?.close() }

    fun send(host: String, message: JSONObject) {
        val bytes = JSONObject().put("v", 1).put("created", System.currentTimeMillis() / 1000)
            .put("message", message).toString().toByteArray(Charsets.UTF_8)
        require(bytes.size in 1..62000)
        val signature = proof("focus-clipboard-lan-v1\n", bytes)
        Socket().use { connection ->
            connection.connect(InetSocketAddress(host, 18771), 1500)
            connection.soTimeout = 2000
            val output = DataOutputStream(connection.getOutputStream())
            output.writeInt(bytes.size); output.write(bytes); output.write(signature); output.flush()
            val ack = ByteArray(32).also { DataInputStream(connection.getInputStream()).readFully(it) }
            require(MessageDigest.isEqual(ack, proof("focus-clipboard-ack-v1\n", signature)))
        }
    }
}
