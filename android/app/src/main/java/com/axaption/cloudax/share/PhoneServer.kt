package com.axaption.cloudax.share

import android.content.Context
import android.net.ConnectivityManager
import android.net.Uri
import android.os.Build
import com.axaption.cloudax.core.Identity
import org.json.JSONArray
import org.json.JSONObject
import java.io.BufferedInputStream
import java.io.ByteArrayOutputStream
import java.io.InputStream
import java.io.OutputStream
import java.net.Inet4Address
import java.net.InetSocketAddress
import java.net.Socket
import java.net.URLDecoder
import java.security.KeyStore
import java.security.MessageDigest
import java.security.SecureRandom
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicInteger
import javax.net.ssl.KeyManagerFactory
import javax.net.ssl.SSLContext
import javax.net.ssl.SSLServerSocket

/**
 * The phone's side of protocol v1 (same routes as the Windows agent, see
 * protocol/PROTOCOL.md §6): HTTPS on the LAN with a certificate made from the
 * phone's Keystore identity key, so paired PCs pin the phone's fingerprint.
 * Runs only while sharing is on and the app is open.
 */
class PhoneServer(
    private val context: Context,
    private val store: ShareStore,
    private val fs: SafFs,
    private val phoneName: () -> String,
    private val relay: BrowserRelay,
    private val peers: () -> JSONArray,
    private val log: (String) -> Unit,
) {
    @Volatile private var server: SSLServerSocket? = null
    private val pool = Executors.newCachedThreadPool()
    private val active = AtomicInteger(0)
    private val tickets = ConcurrentHashMap<String, Ticket>()

    private data class Ticket(val clientId: String, val folderId: String, val path: String, val expiresAt: Long)

    val port: Int get() = server?.localPort ?: 0

    @Synchronized
    fun start(): Result<Int> {
        server?.let { return Result.success(it.localPort) }
        return runCatching {
            Identity.publicKey // make sure the key exists
            val ks = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
            val kmf = KeyManagerFactory.getInstance(KeyManagerFactory.getDefaultAlgorithm()).apply { init(ks, null) }
            val ctx = SSLContext.getInstance("TLS").apply { init(kmf.keyManagers, null, SecureRandom()) }
            var s: SSLServerSocket? = null
            for (p in 47102..47110) {
                s = runCatching {
                    (ctx.serverSocketFactory.createServerSocket() as SSLServerSocket).apply {
                        reuseAddress = true
                        bind(InetSocketAddress(p))
                    }
                }.getOrNull()
                if (s != null) break
            }
            val srv = s ?: error("No free port between 47102 and 47110")
            srv.enabledProtocols = srv.supportedProtocols.filter { it == "TLSv1.2" || it == "TLSv1.3" }.toTypedArray()
            server = srv
            Thread({ acceptLoop(srv) }, "cloudax-server").apply { isDaemon = true }.start()
            log("Sharing on port ${srv.localPort}")
            srv.localPort
        }
    }

    @Synchronized
    fun stop() {
        runCatching { server?.close() }
        server = null
    }

    private fun acceptLoop(srv: SSLServerSocket) {
        while (!srv.isClosed) {
            val sock = runCatching { srv.accept() }.getOrNull() ?: continue
            if (active.get() >= 32) {
                runCatching { sock.close() }
                continue
            }
            active.incrementAndGet()
            pool.execute {
                try {
                    sock.soTimeout = 30_000
                    serve(sock)
                } catch (_: Exception) {
                    // handshake failures (wrong pin on the client side, port scanners) end up here
                } finally {
                    runCatching { sock.close() }
                    active.decrementAndGet()
                }
            }
        }
    }

    // ------------------------------------------------------------ HTTP

    private class Req(val method: String, val path: String, val query: Map<String, String>, val headers: Map<String, String>, val body: InputStream, val length: Long)

    private class Res(var status: Int = 200, var json: Any? = null, var headers: MutableMap<String, String> = mutableMapOf(),
                      var stream: (OutputStream.() -> Unit)? = null, var streamLength: Long = 0,
                      var contentType: String = "application/octet-stream")

    private fun serve(sock: Socket) {
        val input = BufferedInputStream(sock.getInputStream(), 64 * 1024)
        val head = ByteArrayOutputStream()
        var matched = 0
        while (matched < 4) {
            val b = input.read()
            if (b < 0) return
            head.write(b)
            matched = when {
                (matched == 0 || matched == 2) && b == '\r'.code -> matched + 1
                (matched == 1 || matched == 3) && b == '\n'.code -> matched + 1
                b == '\r'.code -> 1
                else -> 0
            }
            if (head.size() > 32 * 1024) return
        }
        val lines = head.toString(Charsets.UTF_8.name()).split("\r\n")
        val parts = lines[0].split(" ")
        if (parts.size < 3) return
        val target = parts[1]
        val headers = lines.drop(1).filter { it.contains(':') }.associate { it.substringBefore(':').trim().lowercase() to it.substringAfter(':').trim() }
        val q = target.substringAfter('?', "").split('&').filter { it.isNotEmpty() }.associate {
            URLDecoder.decode(it.substringBefore('='), "UTF-8") to URLDecoder.decode(it.substringAfter('=', ""), "UTF-8")
        }
        val length = headers["content-length"]?.toLongOrNull() ?: 0
        val req = Req(parts[0], target.substringBefore('?'), q, headers, LimitedInput(input, length), length)
        val res = Res()
        try {
            route(req, res, sock)
        } catch (e: FsError) {
            res.status = e.status; res.json = JSONObject().put("error", e.message)
        } catch (e: Exception) {
            res.status = 500; res.json = JSONObject().put("error", "Internal error")
        }
        write(sock.getOutputStream(), res)
    }

    private class LimitedInput(private val inner: InputStream, private var left: Long) : InputStream() {
        override fun read(): Int = if (left <= 0) -1 else inner.read().also { if (it >= 0) left-- }
        override fun read(b: ByteArray, off: Int, len: Int): Int {
            if (left <= 0) return -1
            val n = inner.read(b, off, minOf(len.toLong(), left).toInt())
            if (n > 0) left -= n
            return n
        }
    }

    private fun write(out: OutputStream, res: Res) {
        val reason = mapOf(200 to "OK", 201 to "Created", 202 to "Accepted", 204 to "No Content", 429 to "Too Many Requests", 206 to "Partial Content", 400 to "Bad Request", 401 to "Unauthorized", 403 to "Forbidden",
            404 to "Not Found", 409 to "Conflict", 422 to "Unprocessable Entity", 501 to "Not Implemented", 507 to "Insufficient Storage")[res.status] ?: "Error"
        val body = res.json?.toString()?.toByteArray()
        val sb = StringBuilder("HTTP/1.1 ${res.status} $reason\r\n")
        res.headers.forEach { (k, v) -> sb.append("$k: $v\r\n") }
        sb.append("Cache-Control: no-store\r\nConnection: close\r\n")
        if (res.stream != null) {
            sb.append("Content-Type: ${res.contentType}\r\nContent-Length: ${res.streamLength}\r\n\r\n")
            out.write(sb.toString().toByteArray())
            res.stream!!.invoke(out)
        } else {
            sb.append("Content-Type: application/json; charset=utf-8\r\nContent-Length: ${body?.size ?: 0}\r\n\r\n")
            out.write(sb.toString().toByteArray())
            body?.let { out.write(it) }
        }
        out.flush()
    }

    // ------------------------------------------------------------ routes

    private fun fail(status: Int, msg: String): Nothing = throw FsError(status, msg)

    private fun readJson(req: Req): JSONObject {
        if (req.length > 64 * 1024) fail(413, "Body too large")
        return runCatching { JSONObject(req.body.readBytes().decodeToString()) }.getOrElse { fail(400, "Invalid JSON body") }
    }

    /** Web panels served by CloudAx devices on the LAN (https://<ip>:471xx), plus the development and hosted panels. */
    private fun originAllowed(origin: String) =
        origin in setOf("http://localhost:3000", "http://127.0.0.1:3000", "https://connect.axaption.com") ||
            Regex("""^https://[0-9a-fA-F.:\[\]]+:471\d\d$""").matches(origin)

    private fun route(req: Req, res: Res, sock: Socket) {
        // Browsers (e.g. Chrome on a Chromebox): the panel served by this phone, or one served by another CloudAx device.
        req.headers["origin"]?.let { origin ->
            if (origin != "https://${req.headers["host"]}" && !originAllowed(origin)) fail(403, "Origin not allowed")
            res.headers["Access-Control-Allow-Origin"] = origin
            res.headers["Vary"] = "Origin"
        }
        if (req.method == "OPTIONS") {
            res.status = 204
            res.headers["Access-Control-Allow-Methods"] = "GET, POST, PUT, OPTIONS"
            res.headers["Access-Control-Allow-Headers"] = "authorization, content-type"
            res.headers["Access-Control-Allow-Private-Network"] = "true"
            res.headers["Access-Control-Max-Age"] = "600"
            return
        }
        if (!req.path.startsWith("/api/") && (req.method == "GET" || req.method == "HEAD")) return panel(req, res)
        when {
            req.method == "GET" && req.path == "/api/v1/info" -> res.json = info()
            req.method == "POST" && req.path == "/api/v1/pair" -> pair(req, res)
            req.method == "POST" && req.path == "/api/v1/pair/request" -> pairRequest(req, res, sock)
            req.method == "GET" && req.path == "/api/v1/pair/request" -> pairStatus(req, res)
            req.method == "GET" && req.path == "/api/v1/fs/download" -> download(req, res)
            else -> {
                val token = req.headers["authorization"]?.removePrefix("Bearer ")?.trim() ?: fail(401, "Not paired or access revoked")
                val client = store.clientForToken(token) ?: fail(401, "Not paired or access revoked")
                store.touch(client.id)
                when {
                    req.method == "GET" && req.path == "/api/v1/device" -> res.json = device(client)
                    req.method == "GET" && req.path == "/api/v1/folders" -> res.json = folders()
                    req.method == "GET" && req.path == "/api/v1/fs/list" -> res.json = list(client, req)
                    req.method == "POST" && req.path == "/api/v1/fs/ticket" -> res.json = ticket(client, req)
                    req.method == "PUT" && req.path == "/api/v1/fs/upload" -> upload(client, req, res)
                    req.method == "POST" && req.path in setOf("/api/v1/fs/mkdir", "/api/v1/fs/rename", "/api/v1/fs/delete") -> res.json = op(client, req)
                    req.method == "POST" && req.path == "/api/v1/fs/move" -> fail(501, "Moving isn't supported on Android yet")
                    req.method == "GET" && req.path == "/api/v1/peers" -> res.json = peers()
                    req.method == "PUT" && req.path == "/api/v1/relay/shares" -> {
                        val before = relay.online().any { it.clientId == client.id }
                        relay.putShares(client.id, client.name, readJson(req))
                        if (!before && relay.online().any { it.clientId == client.id }) log("${client.name} is sharing folders with this phone")
                        res.json = JSONObject().put("ok", true)
                    }
                    req.method == "GET" && req.path == "/api/v1/relay/next" -> {
                        val job = relay.next(client.id, client.name)
                        if (job == null) res.status = 204 else res.json = job
                    }
                    req.method == "POST" && req.path == "/api/v1/relay/done" -> {
                        if (req.length > 16L * 1024 * 1024) fail(413, "Body too large")
                        val b = runCatching { JSONObject(req.body.readBytes().decodeToString()) }.getOrElse { fail(400, "Invalid JSON body") }
                        if (!relay.done(client.id, b)) fail(404, "Unknown job")
                        res.json = JSONObject().put("ok", true)
                    }
                    req.method == "PUT" && req.path == "/api/v1/relay/data" -> {
                        val ok = try {
                            relay.dataPut(client.id, req.query["id"] ?: "", req.body, req.length)
                        } catch (e: BrowserRelay.RelayError) {
                            fail(e.status, e.message ?: "Failed")
                        }
                        if (!ok) fail(404, "Unknown job")
                        res.json = JSONObject().put("ok", true)
                    }
                    req.method == "GET" && req.path == "/api/v1/relay/data" -> {
                        val (f, size) = relay.dataGet(client.id, req.query["id"] ?: "") ?: fail(404, "Unknown job")
                        res.streamLength = size
                        res.stream = { f.inputStream().use { BrowserRelay.copy(it, this) } }
                    }
                    req.method == "POST" && req.path == "/api/v1/unpair" -> {
                        store.update { s -> s.copy(clients = s.clients.filter { it.id != client.id }) }
                        log("${client.name} unpaired itself")
                        res.json = JSONObject().put("ok", true)
                    }
                    else -> fail(404, "Unknown endpoint")
                }
            }
        }
    }

    // ------------------------------------------------------------ web panel (the same static panel the PC serves)

    private fun panel(req: Req, res: Res) {
        val p = req.path
        if (p.contains("..")) fail(404, "Not found")
        val am = context.assets
        fun exists(a: String) = runCatching { am.open(a).close(); true }.getOrDefault(false)
        val candidates = if (p.endsWith("/")) listOf("web${p}index.html") else listOf("web$p", "web$p/index.html")
        var asset = candidates.firstOrNull { exists(it) }
        if (asset == null) {
            res.status = 404
            asset = "web/404.html".takeIf { exists(it) } ?: fail(404, "Not found")
        }
        val bytes = am.open(asset).use { it.readBytes() }
        val ext = asset.substringAfterLast('.', "").lowercase()
        res.contentType = mapOf("html" to "text/html; charset=utf-8", "js" to "text/javascript; charset=utf-8", "css" to "text/css; charset=utf-8",
            "svg" to "image/svg+xml", "json" to "application/json", "txt" to "text/plain; charset=utf-8", "ico" to "image/x-icon",
            "png" to "image/png", "woff2" to "font/woff2", "map" to "application/json")[ext] ?: "application/octet-stream"
        res.headers["X-Frame-Options"] = "DENY"
        res.headers["Referrer-Policy"] = "no-referrer"
        res.headers["Cache-Control"] = if (p.startsWith("/_next/static/")) "public, max-age=31536000, immutable" else "no-cache"
        res.streamLength = if (req.method == "HEAD") 0 else bytes.size.toLong()
        res.stream = { if (req.method != "HEAD") write(bytes) }
    }

    private fun info() = JSONObject().put("service", "cloudax-agent").put("protocol", 1).put("id", Identity.deviceId)
        .put("name", phoneName()).put("platform", "android").put("appVersion", "0.1.0").put("fingerprint", Identity.fingerprint)

    private fun pair(req: Req, res: Res) {
        val b = readJson(req)
        val r = store.completePairing(b.optString("code"), b.optString("name"), b.optString("fingerprint"), b.optString("platform"))
        val (client, token) = r.getOrElse { fail(403, it.message ?: "Pairing failed") }
        log("Paired with ${client.name} (read-only)")
        res.status = 201
        res.json = JSONObject().put("token", token).put("clientId", client.id).put("device", device(client))
    }

    private fun pairRequest(req: Req, res: Res, sock: Socket) {
        val b = readJson(req)
        val back = b.optJSONObject("back")
        val backPort = back?.optInt("port") ?: 0
        val backToken = back?.optString("token")?.takeIf { it.length in 16..128 }
        val ip = sock.inetAddress?.hostAddress ?: ""
        val secret = store.addRequest(b.optString("name"), b.optString("platform"), b.optString("fingerprint"), b.optString("deviceId"), ip,
            if (backPort in 1..65535 && backToken != null) backPort else 0, backToken)
            .getOrElse { fail(if (it is IllegalStateException) 429 else 400, it.message ?: "Bad request") }
        log("${b.optString("name").take(80)} wants to pair (from $ip)")
        res.status = 202
        res.json = JSONObject().put("id", secret).put("expiresIn", 120)
    }

    private fun pairStatus(req: Req, res: Res) {
        val (r, client) = store.collect(req.query["id"] ?: "") ?: fail(404, "No such pairing request (it may have expired)")
        res.json = when {
            r.state == 0 -> JSONObject().put("state", "pending")
            r.state == 2 -> JSONObject().put("state", "rejected")
            client == null -> fail(404, "The pairing was removed on the phone")
            else -> JSONObject().put("state", "accepted").put("token", r.token).put("clientId", client.id).put("device", device(client))
        }
    }

    fun localIp(): String? {
        val cm = context.getSystemService(ConnectivityManager::class.java) ?: return null
        val lp = cm.getLinkProperties(cm.activeNetwork) ?: return null
        return lp.linkAddresses.map { it.address }.firstOrNull { it is Inet4Address && !it.isLoopbackAddress }?.hostAddress
    }

    private fun device(c: PhoneClient) = JSONObject()
        .put("id", Identity.deviceId).put("name", phoneName()).put("platform", "android")
        .put("os", "Android ${Build.VERSION.RELEASE} · ${Build.MANUFACTURER} ${Build.MODEL}")
        .put("appVersion", "0.1.0").put("presence", "online").put("path", "lan").put("quality", 100)
        .put("latencyMs", JSONObject.NULL).put("localIp", localIp() ?: JSONObject.NULL).put("publicEndpoint", JSONObject.NULL)
        .put("lastSeen", System.currentTimeMillis()).put("authorized", true).put("fingerprint", Identity.fingerprint)
        .put("permissions", JSONArray(c.permissions.toList())).put("pairedAt", c.pairedAt)

    private fun folders(): JSONArray {
        val arr = JSONArray()
        store.current.dirs.forEach { d ->
            arr.put(JSONObject().put("id", d.id).put("deviceId", Identity.deviceId).put("name", d.name).put("path", "Phone · ${d.name}")
                .put("webAccess", true).put("readOnly", d.readOnly))
        }
        return arr
    }

    private fun dir(id: String): SharedDir = store.current.dirs.find { it.id == id } ?: fail(404, "Shared folder not found")

    private fun need(c: PhoneClient, p: String) {
        if (p !in c.permissions) fail(403, "Missing permission $p. Allow it in CloudAx on the phone (Share tab).")
    }

    private fun join(parent: String, name: String) = if (parent == "/") "/$name" else "$parent/$name"

    private fun list(c: PhoneClient, req: Req): JSONArray {
        need(c, "files.read")
        val d = dir(req.query["folder"] ?: "")
        val path = req.query["path"]?.ifEmpty { "/" } ?: "/"
        val tree = Uri.parse(d.uri)
        val doc = fs.require(tree, path)
        if (!doc.dir) fail(400, "Not a folder")
        val arr = JSONArray()
        fs.children(tree, doc.id).forEach { e ->
            arr.put(JSONObject().put("id", "${d.id}:${join(path, e.name)}").put("folderId", d.id).put("parentPath", path).put("name", e.name)
                .put("kind", if (e.dir) "dir" else "file").put("size", if (e.dir) 0 else e.size).put("modified", e.modified))
        }
        return arr
    }

    private fun ticket(c: PhoneClient, req: Req): JSONObject {
        need(c, "files.read")
        val b = readJson(req)
        val d = dir(b.optString("folder"))
        val path = b.optString("path")
        val doc = fs.require(Uri.parse(d.uri), path)
        if (doc.dir) fail(404, "File not found")
        val now = System.currentTimeMillis()
        tickets.entries.removeIf { it.value.expiresAt < now }
        val t = ByteArray(24).also { SecureRandom().nextBytes(it) }.joinToString("") { "%02x".format(it) }
        tickets[t] = Ticket(c.id, d.id, path, now + 60_000)
        val host = req.headers["host"]?.takeIf { h -> h.all { it.isLetterOrDigit() || it in ".:[]-" } } ?: "${localIp()}:$port"
        return JSONObject().put("url", "https://$host/api/v1/fs/download?ticket=$t")
    }

    private fun download(req: Req, res: Res) {
        val t = tickets[req.query["ticket"] ?: ""]?.takeIf { it.expiresAt > System.currentTimeMillis() } ?: fail(403, "Download link expired")
        val c = store.current.clients.find { it.id == t.clientId }?.takeIf { "files.read" in it.permissions } ?: fail(403, "Access revoked")
        val d = dir(t.folderId)
        val tree = Uri.parse(d.uri)
        val doc = fs.require(tree, t.path)
        if (doc.dir) fail(404, "File not found")
        val name = t.path.substringAfterLast('/')
        val size = doc.size
        var from = 0L
        var to = if (size > 0) size - 1 else 0
        req.headers["range"]?.takeIf { it.startsWith("bytes=") && size > 0 }?.let { r ->
            val (a, b) = r.removePrefix("bytes=").split('-', limit = 2).let { it[0] to it.getOrElse(1) { "" } }
            from = a.toLongOrNull() ?: 0
            b.toLongOrNull()?.let { to = minOf(size - 1, it) }
            if (from > to) fail(400, "Bad range")
            res.status = 206
            res.headers["Content-Range"] = "bytes $from-$to/$size"
        }
        res.headers["Accept-Ranges"] = "bytes"
        res.headers["Content-Disposition"] = "attachment; filename*=UTF-8''" + java.net.URLEncoder.encode(name, "UTF-8").replace("+", "%20")
        res.streamLength = if (size > 0) to - from + 1 else 0
        val uri = fs.uri(tree, doc)
        res.stream = {
            context.contentResolver.openInputStream(uri)?.use { input ->
                input.skip(from)
                val buf = ByteArray(256 * 1024)
                var left = res.streamLength
                while (left > 0) {
                    val n = input.read(buf, 0, minOf(buf.size.toLong(), left).toInt())
                    if (n < 0) break
                    write(buf, 0, n)
                    left -= n
                }
            }
        }
        if (from == 0L) log("${c.name} downloaded $name")
    }

    private fun upload(c: PhoneClient, req: Req, res: Res) {
        need(c, "files.write")
        val d = dir(req.query["folder"] ?: "")
        if (d.readOnly) fail(403, "This folder is read-only")
        val tree = Uri.parse(d.uri)
        val name = req.query["name"] ?: fail(400, "Missing name")
        val parent = fs.require(tree, req.query["path"]?.ifEmpty { "/" } ?: "/")
        if (!parent.dir) fail(400, "Not a folder")
        val doc = fs.create(tree, parent, name, dir = false)
        val uri = fs.uri(tree, doc)
        val md = MessageDigest.getInstance("SHA-256")
        var total = 0L
        try {
            context.contentResolver.openOutputStream(uri, "w")!!.use { out ->
                val buf = ByteArray(256 * 1024)
                while (true) {
                    val n = req.body.read(buf)
                    if (n < 0) break
                    md.update(buf, 0, n)
                    out.write(buf, 0, n)
                    total += n
                }
            }
        } catch (e: Exception) {
            runCatching { fs.delete(tree, doc) }
            fail(400, "Upload interrupted")
        }
        if (total != req.length) {
            runCatching { fs.delete(tree, doc) }
            fail(400, "Upload interrupted")
        }
        val digest = md.digest().joinToString("") { "%02x".format(it) }
        val expected = req.query["sha256"]?.lowercase().orEmpty()
        if (expected.isNotEmpty() && expected != digest) {
            runCatching { fs.delete(tree, doc) }
            fail(422, "Integrity check failed: SHA-256 does not match")
        }
        log("${c.name} uploaded $name")
        res.status = 201
        res.json = JSONObject().put("name", name).put("size", total).put("sha256", digest).put("verified", expected.isNotEmpty())
    }

    private fun op(c: PhoneClient, req: Req): JSONObject {
        val isDelete = req.path.endsWith("/delete")
        need(c, if (isDelete) "files.delete" else "files.write")
        val b = readJson(req)
        val d = dir(b.optString("folder"))
        if (d.readOnly) fail(403, "This folder is read-only")
        val tree = Uri.parse(d.uri)
        val path = b.optString("path", "/")
        when {
            req.path.endsWith("/mkdir") -> {
                val parent = fs.require(tree, path)
                fs.create(tree, parent, b.optString("name"), dir = true)
                log("${c.name} created folder ${b.optString("name")}")
            }
            req.path.endsWith("/rename") -> {
                if (path == "/") fail(400, "The shared folder itself can't be renamed")
                val doc = fs.require(tree, path)
                val parent = fs.require(tree, path.substringBeforeLast('/').ifEmpty { "/" })
                fs.rename(tree, doc, parent, b.optString("name"))
                log("${c.name} renamed ${doc.name}")
            }
            else -> {
                if (path == "/") fail(400, "The shared folder itself can't be deleted")
                val doc = fs.require(tree, path)
                fs.delete(tree, doc)
                log("${c.name} deleted ${doc.name}")
            }
        }
        return JSONObject().put("ok", true)
    }
}
