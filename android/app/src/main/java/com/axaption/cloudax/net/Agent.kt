package com.axaption.cloudax.net

import com.axaption.cloudax.core.Identity
import org.json.JSONArray
import org.json.JSONObject
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder
import java.security.SecureRandom
import java.security.cert.CertificateException
import java.security.cert.X509Certificate
import javax.net.ssl.HostnameVerifier
import javax.net.ssl.HttpsURLConnection
import javax.net.ssl.SSLContext
import javax.net.ssl.SSLHandshakeException
import javax.net.ssl.X509TrustManager

class AgentError(message: String, val status: Int) : Exception(message)

/** File operations on one open folder: a paired device (HTTPS) or a browser sharing with this phone (relay). */
interface FileOps {
    fun mkdir(folder: String, path: String, name: String)
    fun rename(folder: String, path: String, name: String)
    fun move(folder: String, path: String, target: String)
    fun delete(folder: String, path: String)
}

/**
 * Trusts exactly one server key: the device fingerprint we paired with (or the
 * one discovery announced). No certificate authorities are involved, so neither
 * a rogue Wi-Fi nor a fake "CloudAx" on the network can impersonate the PC.
 * When [expected] is null (first contact by typed address) any key is accepted
 * and recorded in [seen] so the user can compare it before pairing.
 */
class PinnedTrust(private val expected: String?) : X509TrustManager {
    @Volatile var seen: String? = null
        private set

    override fun checkServerTrusted(chain: Array<out X509Certificate>, authType: String?) {
        if (chain.isEmpty()) throw CertificateException("No certificate")
        val fp = Identity.fingerprintOf(chain[0].publicKey.encoded)
        seen = fp
        if (expected != null && fp != expected) throw CertificateException("Device key mismatch")
    }

    override fun checkClientTrusted(chain: Array<out X509Certificate>, authType: String?) =
        throw CertificateException("Not a server")

    override fun getAcceptedIssuers(): Array<X509Certificate> = emptyArray()
}

/** HTTPS client for the CloudAx agent API on one device (protocol v1, see protocol/PROTOCOL.md §6). */
class Agent(val host: String, val port: Int, fingerprint: String?, private val token: String?) : FileOps {
    val trust = PinnedTrust(fingerprint)
    private val ssl = SSLContext.getInstance("TLS").apply { init(null, arrayOf(trust), SecureRandom()) }.socketFactory
    // Identity is proven by the pinned key, not by the host name (devices have no public certificates).
    private val anyHost = HostnameVerifier { _, _ -> true }

    private val base = "https://" + (if (host.contains(':')) "[$host]" else host) + ":" + port

    private fun open(urlOrPath: String, method: String = "GET", readTimeout: Int = 15_000): HttpsURLConnection {
        val url = URL(if (urlOrPath.startsWith("https://")) urlOrPath else base + urlOrPath)
        if (!url.toString().startsWith(base)) throw AgentError("Unexpected address from device", 0)
        val c = url.openConnection() as HttpsURLConnection
        c.sslSocketFactory = ssl
        c.hostnameVerifier = anyHost
        c.requestMethod = method
        c.connectTimeout = 5_000
        c.readTimeout = readTimeout
        c.useCaches = false
        token?.let { c.setRequestProperty("Authorization", "Bearer $it") }
        return c
    }

    private fun <T> call(path: String, method: String = "GET", body: JSONObject? = null, parse: (String) -> T): T {
        val c = open(path, method)
        try {
            if (body != null) {
                val bytes = body.toString().toByteArray()
                c.doOutput = true
                c.setRequestProperty("Content-Type", "application/json")
                c.setFixedLengthStreamingMode(bytes.size)
                c.outputStream.use { it.write(bytes) }
            }
            return parse(readResponse(c))
        } catch (e: SSLHandshakeException) {
            throw AgentError("This device's key doesn't match the one you paired with. It may not be your PC.", 0)
        } catch (e: AgentError) {
            throw e
        } catch (e: IOException) {
            throw AgentError("Can't reach the device. Is CloudAx running and on the same Wi-Fi?", 0)
        } finally {
            c.disconnect()
        }
    }

    private fun readResponse(c: HttpURLConnection): String {
        val code = c.responseCode
        val text = (if (code in 200..299) c.inputStream else c.errorStream)?.use { it.readBytes().decodeToString() } ?: ""
        if (code !in 200..299) {
            val msg = runCatching { JSONObject(text).optString("error") }.getOrNull()?.takeIf { it.isNotBlank() }
            throw AgentError(msg ?: "Request failed ($code)", code)
        }
        return text
    }

    private fun q(s: String) = URLEncoder.encode(s, "UTF-8")

    fun info(): JSONObject = call("/api/v1/info") { JSONObject(it) }
    fun pair(code: String, name: String, platform: String = "android"): JSONObject =
        call("/api/v1/pair", "POST", JSONObject().put("code", code).put("name", name).put("fingerprint", Identity.fingerprint).put("platform", platform)) { JSONObject(it) }
    /** Pairing request without a code (protocol 6.4). Returns the secret id to poll with. */
    fun pairRequest(name: String, back: JSONObject?): String =
        call("/api/v1/pair/request", "POST", JSONObject().put("name", name).put("fingerprint", Identity.fingerprint).put("platform", "android")
            .put("deviceId", Identity.deviceId).apply { if (back != null) put("back", back) }) { JSONObject(it).getString("id") }
    fun pairStatus(secret: String): JSONObject = call("/api/v1/pair/request?id=${q(secret)}") { JSONObject(it) }
    fun device(): JSONObject = call("/api/v1/device") { JSONObject(it) }
    fun folders(): JSONArray = call("/api/v1/folders") { JSONArray(it) }
    fun list(folder: String, path: String): JSONArray = call("/api/v1/fs/list?folder=${q(folder)}&path=${q(path)}") { JSONArray(it) }
    override fun mkdir(folder: String, path: String, name: String) = call("/api/v1/fs/mkdir", "POST", JSONObject().put("folder", folder).put("path", path).put("name", name)) { }
    override fun rename(folder: String, path: String, name: String) = call("/api/v1/fs/rename", "POST", JSONObject().put("folder", folder).put("path", path).put("name", name)) { }
    override fun move(folder: String, path: String, target: String) = call("/api/v1/fs/move", "POST", JSONObject().put("folder", folder).put("path", path).put("target", target)) { }
    override fun delete(folder: String, path: String) = call("/api/v1/fs/delete", "POST", JSONObject().put("folder", folder).put("path", path)) { }
    fun unpair() = call("/api/v1/unpair", "POST", JSONObject()) { }

    /** Streams a file from the device into [out]. */
    fun download(folder: String, path: String, out: OutputStream, onProgress: (Long, Long) -> Unit, cancelled: () -> Boolean) {
        val url = call("/api/v1/fs/ticket", "POST", JSONObject().put("folder", folder).put("path", path)) { JSONObject(it).getString("url") }
        // The ticket URL echoes the host we used, so it must point at the same device.
        val ticketPath = url.substring(url.indexOf("/api/v1/"))
        val c = open(ticketPath, readTimeout = 60_000)
        try {
            if (c.responseCode !in 200..299) readResponse(c)
            val total = c.contentLengthLong
            c.inputStream.use { input -> copy(input, out, total, onProgress, cancelled) }
        } catch (e: IOException) {
            throw AgentError("Download interrupted", 0)
        } finally {
            c.disconnect()
        }
    }

    /** Streams [input] (exactly [size] bytes) to the device, which verifies [sha256]. Returns the device's hash. */
    fun upload(folder: String, path: String, name: String, size: Long, sha256: String, input: InputStream,
               onProgress: (Long, Long) -> Unit, cancelled: () -> Boolean): String {
        val c = open("/api/v1/fs/upload?folder=${q(folder)}&path=${q(path)}&name=${q(name)}&sha256=$sha256", "PUT", readTimeout = 120_000)
        try {
            c.doOutput = true
            c.setRequestProperty("Content-Type", "application/octet-stream")
            c.setFixedLengthStreamingMode(size)
            c.outputStream.use { out -> copy(input, out, size, onProgress, cancelled) }
            return JSONObject(readResponse(c)).optString("sha256")
        } catch (e: AgentError) {
            throw e
        } catch (e: IOException) {
            throw AgentError(if (cancelled()) "Canceled" else "Upload interrupted", 0)
        } finally {
            c.disconnect()
        }
    }

    private fun copy(input: InputStream, out: OutputStream, total: Long, onProgress: (Long, Long) -> Unit, cancelled: () -> Boolean) {
        val buf = ByteArray(256 * 1024)
        var done = 0L
        var last = 0L
        while (true) {
            if (cancelled()) throw IOException("Canceled")
            val n = input.read(buf)
            if (n < 0) break
            out.write(buf, 0, n)
            done += n
            val now = System.currentTimeMillis()
            if (now - last > 200) {
                onProgress(done, total)
                last = now
            }
        }
        onProgress(done, total)
    }
}
