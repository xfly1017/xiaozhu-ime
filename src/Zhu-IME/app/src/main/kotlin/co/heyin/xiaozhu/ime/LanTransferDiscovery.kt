package co.heyin.xiaozhu.ime

import android.util.Base64
import org.json.JSONObject
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress
import java.net.InetSocketAddress
import java.net.SocketTimeoutException
import java.security.MessageDigest
import java.security.SecureRandom

/** Signed, page-scoped presence on the current LAN. */
internal class LanTransferDiscovery(
    private val ownId: String,
    private val kind: String,
    private val port: Int,
    private val sign: (ByteArray) -> ByteArray,
    private val onChange: (List<Peer>) -> Unit
) {
    data class Peer(val id: String, val kind: String, val host: String,
                    val port: Int, val seen: Long)

    private val peers = LinkedHashMap<String, Peer>()
    private val flags = Base64.URL_SAFE or Base64.NO_WRAP or Base64.NO_PADDING
    private val kinds = mapOf("xiaozhu" to 18765, "android-ime" to 18766,
        "windows-ime" to 18767)
    private val devicePattern = Regex("[A-Za-z0-9_-]{16,80}")
    private var socket: DatagramSocket? = null
    @Volatile private var running = false

    fun start() {
        if (running) return
        running = true
        Thread(::loop, "focus-transfer-discovery").start()
    }

    fun stop() {
        running = false
        socket?.close()
    }

    private fun canonical(id: String, type: String, targetPort: Int, nonce: String): ByteArray =
        "focus-discovery-v1\n$id\n$type\n$targetPort\n$nonce".toByteArray(Charsets.US_ASCII)

    private fun announce(): ByteArray {
        val nonce = Base64.encodeToString(ByteArray(8).also(SecureRandom()::nextBytes), flags)
        val proof = Base64.encodeToString(sign(canonical(ownId, kind, port, nonce)), flags)
        return JSONObject().put("v", 1).put("id", ownId).put("kind", kind)
            .put("port", port).put("nonce", nonce).put("proof", proof)
            .toString().toByteArray(Charsets.US_ASCII)
    }

    private fun verify(bytes: ByteArray, length: Int, host: InetAddress): Peer? {
        if (length > 512 || !host.isSiteLocalAddress) return null
        return try {
            val data = JSONObject(String(bytes, 0, length, Charsets.US_ASCII))
            if (data.optInt("v", -1) != 1) return null
            val id = data.optString("id")
            val type = data.optString("kind")
            val targetPort = data.optInt("port", -1)
            val nonce = data.optString("nonce")
            val proofText = data.optString("proof")
            if (!devicePattern.matches(id) || id == ownId || kinds[type] != targetPort ||
                !Regex("[A-Za-z0-9_-]{11}").matches(nonce) ||
                !Regex("[A-Za-z0-9_-]{43}").matches(proofText)) return null
            val proof = Base64.decode(proofText, flags)
            if (!MessageDigest.isEqual(sign(canonical(id, type, targetPort, nonce)), proof)) return null
            Peer(id, type, host.hostAddress ?: return null, targetPort, System.currentTimeMillis())
        } catch (_: Exception) {
            null
        }
    }

    private fun loop() {
        try {
            DatagramSocket(null).use { connection ->
                connection.reuseAddress = true
                connection.broadcast = true
                connection.bind(InetSocketAddress("0.0.0.0", 18770))
                connection.soTimeout = 1000
                socket = connection
                var nextSend = 0L
                while (running) {
                    val now = System.currentTimeMillis()
                    if (now >= nextSend) {
                        val bytes = announce()
                        connection.send(DatagramPacket(bytes, bytes.size,
                            InetAddress.getByName("255.255.255.255"), 18770))
                        nextSend = now + 3000
                    }
                    val buffer = ByteArray(1024)
                    val packet = DatagramPacket(buffer, buffer.size)
                    try {
                        connection.receive(packet)
                        verify(buffer, packet.length, packet.address)?.let { peer ->
                            val old = peers.put(peer.id, peer)
                            if (old == null || old.host != peer.host) onChange(peers.values.toList())
                        }
                    } catch (_: SocketTimeoutException) { }
                    val expired = peers.values.filter { now - it.seen > 10_000 }.map { it.id }
                    if (expired.isNotEmpty()) {
                        expired.forEach(peers::remove)
                        onChange(peers.values.toList())
                    }
                }
            }
        } catch (_: Exception) {
            onChange(emptyList())
        } finally {
            socket = null
        }
    }
}
