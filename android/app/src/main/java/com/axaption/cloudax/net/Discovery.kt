package com.axaption.cloudax.net

import android.content.Context
import android.net.wifi.WifiManager
import com.axaption.cloudax.core.Identity
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import org.json.JSONObject
import java.net.DatagramPacket
import java.net.InetAddress
import java.net.MulticastSocket
import java.net.SocketTimeoutException

data class Peer(
    val id: String,
    val name: String,
    val platform: String,
    val fingerprint: String,
    val ip: String,
    val tlsPort: Int,
    val lastSeen: Long,
)

/**
 * LAN discovery (protocol §7): UDP multicast 239.255.67.88:47101, TTL 1.
 * Listens for CloudAx devices and announces this phone every 5 seconds.
 * Runs only while the app is in the foreground.
 */
class Discovery(private val context: Context, private val deviceName: () -> String, private val tlsPort: () -> Int = { 0 }) {
    private val _peers = MutableStateFlow<List<Peer>>(emptyList())
    val peers: StateFlow<List<Peer>> = _peers
    private var job: Job? = null

    fun start(scope: CoroutineScope) {
        if (job?.isActive == true) return
        job = scope.launch(Dispatchers.IO) {
            val wifi = context.applicationContext.getSystemService(Context.WIFI_SERVICE) as WifiManager
            val lock = wifi.createMulticastLock("cloudax-discovery").apply { setReferenceCounted(false); acquire() }
            val group = InetAddress.getByName(GROUP)
            try {
                MulticastSocket(PORT).use { s ->
                    @Suppress("DEPRECATION") s.joinGroup(group)
                    s.timeToLive = 1
                    s.soTimeout = 1000
                    val buf = ByteArray(2048)
                    var lastSend = 0L
                    while (isActive) {
                        val now = System.currentTimeMillis()
                        if (now - lastSend >= 5000) {
                            lastSend = now
                            val msg = JSONObject()
                                .put("cloudax", 1).put("id", Identity.deviceId).put("name", deviceName())
                                .put("platform", "android").put("appVersion", "0.1.0")
                                .put("fingerprint", Identity.fingerprint).put("port", 0).put("tlsPort", tlsPort())
                                .toString().toByteArray()
                            runCatching { s.send(DatagramPacket(msg, msg.size, group, PORT)) }
                            _peers.value = _peers.value.filter { now - it.lastSeen < 20_000 }
                        }
                        val p = DatagramPacket(buf, buf.size)
                        try {
                            s.receive(p)
                        } catch (_: SocketTimeoutException) {
                            continue
                        }
                        val j = runCatching { JSONObject(String(p.data, 0, p.length)) }.getOrNull() ?: continue
                        if (j.optInt("cloudax") != 1) continue
                        val id = j.optString("id")
                        if (id.isBlank() || id == Identity.deviceId || id.length > 64) continue
                        val peer = Peer(
                            id = id,
                            name = j.optString("name").take(80),
                            platform = j.optString("platform").take(16),
                            fingerprint = j.optString("fingerprint").take(64),
                            ip = p.address.hostAddress ?: continue,
                            tlsPort = j.optInt("tlsPort"),
                            lastSeen = System.currentTimeMillis(),
                        )
                        _peers.value = _peers.value.filter { it.id != id } + peer
                    }
                }
            } catch (_: Exception) {
                // No Wi-Fi or multicast blocked: manual pairing by address still works.
            } finally {
                lock.release()
            }
        }
    }

    fun stop() {
        job?.cancel()
        job = null
    }

    companion object {
        const val GROUP = "239.255.67.88"
        const val PORT = 47101
    }
}
