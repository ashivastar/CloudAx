package com.axaption.cloudax

import android.app.Application
import android.content.ContentValues
import android.content.Intent
import android.net.Uri
import android.provider.DocumentsContract
import android.os.Build
import android.os.Environment
import android.os.SystemClock
import android.provider.MediaStore
import android.provider.OpenableColumns
import android.provider.Settings
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.axaption.cloudax.core.Identity
import com.axaption.cloudax.core.Link
import com.axaption.cloudax.core.SecureStore
import com.axaption.cloudax.net.Agent
import com.axaption.cloudax.net.AgentError
import com.axaption.cloudax.net.Discovery
import com.axaption.cloudax.net.FileOps
import com.axaption.cloudax.share.BrowserRelay
import com.axaption.cloudax.share.PhoneServer
import com.axaption.cloudax.share.SafFs
import com.axaption.cloudax.share.ShareStore
import com.axaption.cloudax.share.SharedDir
import android.net.wifi.WifiManager
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.sync.Semaphore
import kotlinx.coroutines.sync.withPermit
import java.net.InetSocketAddress
import java.net.Socket
import kotlinx.coroutines.Job
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.io.IOException
import java.io.InputStream
import java.security.MessageDigest
import java.util.concurrent.atomic.AtomicBoolean

data class Folder(val id: String, val name: String, val path: String, val readOnly: Boolean)
data class Entry(val name: String, val dir: Boolean, val size: Long, val modified: Long)

data class DeviceStatus(
    val checked: Boolean = false,
    val online: Boolean = false,
    val latencyMs: Long? = null,
    val os: String = "",
    val appVersion: String = "",
    val localIp: String? = null,
    val permissions: Set<String> = emptySet(),
    val folders: List<Folder> = emptyList(),
    val error: String? = null,
    val revoked: Boolean = false,
    val lastSeen: Long = 0,
)

enum class TState { Hashing, Running, Done, Failed, Canceled }

data class Transfer(
    val id: Long,
    val upload: Boolean,
    val deviceName: String,
    val fileName: String,
    val size: Long,
    val done: Long,
    val state: TState,
    val error: String? = null,
    val note: String? = null,
)

/** A pairing request this phone sent. state: 0 connecting, 1 waiting, 2 paired, 3 rejected, 4 failed */
data class Outgoing(val id: Long, val name: String, val host: String, val port: Int, val state: Int, val error: String? = null)

/** A CloudAx device found on this Wi-Fi (discovery or scan). */
data class Nearby(val id: String, val name: String, val platform: String, val fingerprint: String, val ip: String, val port: Int)

fun stripSuffix(n: String) = n.removeSuffix(" (Android)").removeSuffix(" (Windows)").removeSuffix(" (ChromeOS)")

fun joinPath(parent: String, name: String) = if (parent == "/") "/$name" else "$parent/$name"

class AppModel(private val app: Application) : AndroidViewModel(app) {
    private val store = SecureStore(app)

    val phoneName: String =
        Settings.Global.getString(app.contentResolver, Settings.Global.DEVICE_NAME)?.takeIf { it.isNotBlank() } ?: Build.MODEL

    var links by mutableStateOf(store.loadLinks())
        private set
    val status = mutableStateMapOf<String, DeviceStatus>()
    // ---- sharing this phone's folders
    val share = ShareStore(app)
    private val safFs = SafFs(app)
    private val _shareLog = MutableStateFlow<List<String>>(emptyList())
    val shareLog: StateFlow<List<String>> = _shareLog
    /** Folders that browsers (e.g. a Chromebox) share with this phone. */
    val relay = BrowserRelay(java.io.File(app.cacheDir, "relay")).also { it.clearTemp() }
    private val _browsers = MutableStateFlow<List<BrowserRelay.Browser>>(emptyList())
    val browsers: StateFlow<List<BrowserRelay.Browser>> = _browsers

    private val server: PhoneServer = PhoneServer(app, share, safFs, { phoneName }, relay, { peersJson() }) { msg ->
        val t = java.text.DateFormat.getTimeInstance(java.text.DateFormat.SHORT).format(java.util.Date())
        _shareLog.update { (listOf("$t  $msg") + it).take(50) }
    }
    fun phoneIp(): String? = server.localIp()
    private var visible = false

    val discovery: Discovery = Discovery(app, { phoneName }, { server.port })

    private fun peersJson(): JSONArray = JSONArray().apply {
        discovery.peers.value.forEach {
            put(JSONObject().put("id", it.id).put("name", it.name).put("platform", it.platform).put("fingerprint", it.fingerprint)
                .put("ip", it.ip).put("tlsPort", it.tlsPort).put("lastSeen", it.lastSeen))
        }
    }

    fun isWeb(deviceId: String) = deviceId.startsWith("web~")

    /** A stand-in link for a browser sharing with this phone (no address: it comes to us). */
    fun webLink(deviceId: String, list: List<BrowserRelay.Browser> = _browsers.value): Link? =
        list.find { "web~" + it.clientId == deviceId }?.let { Link(deviceId, it.clientName.removeSuffix(" (web panel)"), "web", "", 0, "", "", 0) }

    private fun ops(link: Link): FileOps = if (isWeb(link.deviceId)) {
        val cid = link.deviceId.removePrefix("web~")
        object : FileOps {
            override fun mkdir(folder: String, path: String, name: String) = relay.control(cid, JSONObject().put("op", "mkdir").put("folder", folder).put("path", path).put("name", name))
            override fun rename(folder: String, path: String, name: String) = relay.control(cid, JSONObject().put("op", "rename").put("folder", folder).put("path", path).put("name", name))
            override fun move(folder: String, path: String, target: String) = relay.control(cid, JSONObject().put("op", "move").put("folder", folder).put("path", path).put("target", target))
            override fun delete(folder: String, path: String) = relay.control(cid, JSONObject().put("op", "delete").put("folder", folder).put("path", path))
        }
    } else agent(link)

    private val _transfers = MutableStateFlow<List<Transfer>>(emptyList())
    val transfers: StateFlow<List<Transfer>> = _transfers
    private val cancelFlags = HashMap<Long, AtomicBoolean>()
    private var nextId = 1L
    private var pollJob: Job? = null
    private var browserJob: Job? = null

    // ------------------------------------------------------------ lifecycle

    /** Network activity only while the app is visible (battery; Android background limits). */
    fun onForeground(visible: Boolean) {
        this.visible = visible
        applySharing()
        if (visible) {
            discovery.start(viewModelScope)
            if (browserJob?.isActive != true) browserJob = viewModelScope.launch {
                while (isActive) {
                    _browsers.value = relay.online()
                    delay(2000)
                }
            }
            if (pollJob?.isActive != true) {
                pollJob = viewModelScope.launch {
                    while (isActive) {
                        refreshAll()
                        delay(5000)
                    }
                }
            }
        } else {
            discovery.stop()
            pollJob?.cancel()
            browserJob?.cancel()
        }
    }

    fun agent(l: Link) = Agent(l.host, l.port, l.fingerprint, l.token)

    // ------------------------------------------------------------ sharing

    /** The phone's HTTPS server runs only while sharing is on AND the app is on screen. */
    private fun applySharing() {
        viewModelScope.launch(Dispatchers.IO) {
            if (share.current.enabled && visible) {
                val r = server.start()
                share.update(persist = false) { it.copy(serverPort = r.getOrDefault(0), serverError = r.exceptionOrNull()?.message) }
            } else {
                server.stop()
                share.update(persist = false) { it.copy(serverPort = 0, serverError = null) }
            }
        }
    }

    fun setSharing(on: Boolean) {
        share.update { it.copy(enabled = on) }
        applySharing()
    }

    fun addSharedDir(uri: Uri) {
        val flags = Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION
        runCatching { app.contentResolver.takePersistableUriPermission(uri, flags) }
        val docId = DocumentsContract.getTreeDocumentId(uri)
        val name = docId.substringAfterLast(':').substringAfterLast('/').ifBlank { if (docId.endsWith(":")) "Phone storage" else "Folder" }
        if (share.current.dirs.any { it.uri == uri.toString() }) return
        val id = "f-" + java.util.UUID.randomUUID().toString().take(8)
        share.update { it.copy(dirs = it.dirs + SharedDir(id, name, uri.toString(), readOnly = false)) }
    }

    fun removeSharedDir(id: String) {
        val d = share.current.dirs.find { it.id == id } ?: return
        runCatching {
            app.contentResolver.releasePersistableUriPermission(Uri.parse(d.uri), Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION)
        }
        share.update { s -> s.copy(dirs = s.dirs.filter { it.id != id }) }
    }

    fun toggleReadOnly(id: String) = share.update { s -> s.copy(dirs = s.dirs.map { if (it.id == id) it.copy(readOnly = !it.readOnly) else it }) }
    fun newPairingCode() = share.newCode()
    fun cancelPairingCode() = share.cancelCode()

    fun setClientPermission(id: String, perm: String, on: Boolean) = share.update { s ->
        s.copy(clients = s.clients.map { if (it.id == id) it.copy(permissions = if (on) it.permissions + perm else it.permissions - perm) else it })
    }

    fun revokeClient(id: String) = share.update { s -> s.copy(clients = s.clients.filter { it.id != id }) }

    suspend fun refreshAll() = coroutineScope { links.forEach { launch { refresh(it) } } }

    suspend fun refresh(link: Link) {
        var l = link
        // Follow the PC if its IP changed (DHCP): discovery shows the same key at a new address.
        discovery.peers.value.find { it.id == l.deviceId && it.tlsPort > 0 && it.fingerprint == l.fingerprint }?.let { p ->
            if (p.ip != l.host || p.tlsPort != l.port) {
                l = l.copy(host = p.ip, port = p.tlsPort)
                updateLink(l)
            }
        }
        val t0 = SystemClock.elapsedRealtime()
        val r = withContext(Dispatchers.IO) {
            runCatching {
                val a = agent(l)
                a.device() to a.folders()
            }
        }
        val prev = status[l.deviceId] ?: DeviceStatus()
        r.onSuccess { (d, f) ->
            status[l.deviceId] = DeviceStatus(
                checked = true,
                online = true,
                latencyMs = (SystemClock.elapsedRealtime() - t0) / 2,
                os = d.optString("os"),
                appVersion = d.optString("appVersion"),
                localIp = d.optString("localIp").takeIf { it.isNotBlank() && it != "null" },
                permissions = d.optJSONArray("permissions").strings().toSet(),
                folders = (0 until f.length()).map { i ->
                    val o = f.getJSONObject(i)
                    Folder(o.getString("id"), o.optString("name"), o.optString("path"), o.optBoolean("readOnly"))
                }.filterNot { it.id.startsWith("via~${Identity.deviceId}~") }, // our own folders, offered back by the PC
                lastSeen = System.currentTimeMillis(),
            )
            val name = d.optString("name")
            if (name.isNotBlank() && name != l.name) updateLink(l.copy(name = name))
        }.onFailure { e ->
            val revoked = (e as? AgentError)?.status == 401
            status[l.deviceId] = prev.copy(
                checked = true,
                online = revoked,
                latencyMs = null,
                revoked = revoked,
                permissions = if (revoked) emptySet() else prev.permissions,
                error = if (revoked) "This PC removed this phone's access. Remove it here and pair again." else e.message,
            )
        }
    }

    private fun updateLink(l: Link) {
        links = links.map { if (it.deviceId == l.deviceId) l else it }
        store.saveLinks(links)
    }

    // ------------------------------------------------------------ pairing

    /** First contact: returns the device info and the key it presented. */
    suspend fun probe(host: String, port: Int, expected: String?): Pair<JSONObject, String> = withContext(Dispatchers.IO) {
        val a = Agent(host, port, expected, null)
        val info = a.info()
        info to (a.trust.seen ?: "")
    }

    suspend fun pair(host: String, port: Int, fingerprint: String, code: String): Link {
        val link = withContext(Dispatchers.IO) {
            val r = Agent(host, port, fingerprint, null).pair(code.filter { it.isLetterOrDigit() }.uppercase(), "$phoneName (Android)")
            val dev = r.getJSONObject("device")
            Link(
                deviceId = dev.getString("id"),
                name = dev.optString("name", "PC"),
                platform = dev.optString("platform", "windows"),
                host = host,
                port = port,
                fingerprint = fingerprint,
                token = r.getString("token"),
                pairedAt = System.currentTimeMillis(),
            )
        }
        links = links.filter { it.deviceId != link.deviceId } + link
        store.saveLinks(links)
        refresh(link)
        return link
    }

    fun forget(link: Link) {
        viewModelScope.launch {
            withContext(Dispatchers.IO) { runCatching { agent(link).unpair() } }
            links = links.filter { it.deviceId != link.deviceId }
            status.remove(link.deviceId)
            store.saveLinks(links)
        }
    }

    // ------------------------------------------------------------ pairing requests (no code)

    private val _outgoing = MutableStateFlow<List<Outgoing>>(emptyList())
    val outgoing: StateFlow<List<Outgoing>> = _outgoing
    private val _scan = MutableStateFlow<List<Nearby>>(emptyList())
    val scanHits: StateFlow<List<Nearby>> = _scan
    private val _scanning = MutableStateFlow(false)
    val scanning: StateFlow<Boolean> = _scanning
    private var nextOut = 1L

    private fun setOut(id: Long, fn: (Outgoing) -> Outgoing) = _outgoing.update { l -> l.map { if (it.id == id) fn(it) else it } }

    /** Accept: the device gets read-only access; if it offered a way back in, this phone can open its folders too. */
    fun answerRequest(id: String, accept: Boolean, done: (String) -> Unit) {
        viewModelScope.launch {
            share.answer(id, accept)
                .onSuccess { r ->
                    if (accept && r.backPort > 0 && r.backToken != null && r.deviceId.isNotBlank()) {
                        val l = Link(r.deviceId, stripSuffix(r.name), r.platform, r.ip, r.backPort, r.fingerprint, r.backToken, System.currentTimeMillis())
                        // Already linked to that device's key: keep the address that works.
                        if (links.none { it.deviceId == l.deviceId && it.fingerprint == l.fingerprint }) {
                            links = links + l
                            store.saveLinks(links)
                            refresh(l)
                        }
                        done("Paired with ${l.name} both ways")
                    } else done(if (accept) "Paired with ${stripSuffix(r.name)}" else "Request rejected")
                }
                .onFailure { done(it.message ?: "Failed") }
        }
    }

    /** Asks another device to pair; it accepts on its own screen. Progress shows in [outgoing]. */
    fun sendRequest(host: String, port: Int, expected: String?) {
        val id = nextOut++
        _outgoing.update { l -> (listOf(Outgoing(id, host, host, port, 0)) + l.filterNot { it.host == host && it.port == port && it.state >= 2 }).take(10) }
        viewModelScope.launch {
            var back: String? = null
            val result = runCatching {
                val (info, seen) = probe(host, port, expected)
                if (info.optString("service") != "cloudax-agent" || seen != info.optString("fingerprint")) throw AgentError("That isn't a CloudAx device.", 0)
                val name = stripSuffix(info.optString("name").ifBlank { host })
                setOut(id) { it.copy(name = name) }
                if (seen == Identity.fingerprint) throw AgentError("That address is this phone.", 0)
                // two-way: when this phone accepts connections, let the other device in too (activated only if it accepts)
                val sp = share.current.serverPort
                val backObj = if (share.current.enabled && sp > 0) {
                    val plat = info.optString("platform")
                    val suffix = mapOf("android" to " (Android)", "windows" to " (Windows)", "chromeos" to " (ChromeOS)")[plat] ?: ""
                    back = share.reserve(name + suffix, seen, plat)
                    JSONObject().put("port", sp).put("token", back)
                } else null
                val a = Agent(host, port, seen, null)
                val secret = withContext(Dispatchers.IO) {
                    try {
                        a.pairRequest("$phoneName (Android)", backObj)
                    } catch (e: AgentError) {
                        throw if (e.status == 404) AgentError("That device's CloudAx is too old for requests. Use a pairing code.", 404) else e
                    }
                }
                setOut(id) { it.copy(state = 1) }
                val until = System.currentTimeMillis() + 130_000
                var answer: JSONObject? = null
                while (answer == null && System.currentTimeMillis() < until) {
                    delay(2000)
                    val r = withContext(Dispatchers.IO) { runCatching { a.pairStatus(secret) } }
                    val e = r.exceptionOrNull()
                    if (e is AgentError && e.status == 404) break
                    val o = r.getOrNull() ?: continue
                    if (o.optString("state") != "pending") answer = o
                }
                when (answer?.optString("state")) {
                    "accepted" -> {
                        val dev = answer.getJSONObject("device")
                        val link = Link(dev.getString("id"), dev.optString("name", name), dev.optString("platform", "windows"), host, port, seen,
                            answer.getString("token"), System.currentTimeMillis())
                        links = links.filter { it.deviceId != link.deviceId } + link
                        store.saveLinks(links)
                        back?.let { share.activate(it, true) }
                        back = null
                        setOut(id) { it.copy(state = 2, error = null) }
                        refresh(link)
                    }
                    "rejected" -> setOut(id) { it.copy(state = 3, error = "$name rejected the request.") }
                    else -> setOut(id) { it.copy(state = 4, error = "No answer from $name (requests expire after 2 minutes).") }
                }
            }
            back?.let { share.activate(it, false) }
            result.onFailure { e -> setOut(id) { it.copy(state = 4, error = e.message ?: "Failed") } }
        }
    }

    /** Finds CloudAx devices on this Wi-Fi by trying port 47102 on every address of the /24 network. */
    fun scan() {
        if (_scanning.value) return
        _scanning.value = true
        viewModelScope.launch {
            val hits = withContext(Dispatchers.IO) {
                val me = server.localIp() ?: return@withContext emptyList()
                val prefix = me.substringBeforeLast('.')
                val gate = Semaphore(48)
                coroutineScope {
                    (1..254).map { "$prefix.$it" }.filter { it != me }
                        .map { ip -> async { gate.withPermit { probeIp(ip) } } }
                        .awaitAll().filterNotNull()
                }
            }
            _scan.value = hits
            _scanning.value = false
        }
    }

    private fun probeIp(ip: String): Nearby? {
        try {
            Socket().use { it.connect(InetSocketAddress(ip, 47102), 450) }
        } catch (_: Exception) {
            return null
        }
        val a = Agent(ip, 47102, null, null)
        val info = runCatching { a.info() }.getOrNull() ?: return null
        val fp = a.trust.seen ?: return null
        if (info.optString("service") != "cloudax-agent" || info.optString("fingerprint") != fp || info.optString("id") == Identity.deviceId) return null
        return Nearby(info.optString("id"), stripSuffix(info.optString("name")), info.optString("platform"), fp, ip, 47102)
    }

    /** CloudAx.html for a Chromebox: opening it in Chrome goes straight to this phone's (or a paired PC's) panel. */
    fun launcherFile(): java.io.File {
        val urls = mutableListOf<Pair<String, String>>()
        val ip = phoneIp()
        if (share.current.enabled && share.current.serverPort > 0 && ip != null) urls += "https://$ip:${share.current.serverPort}" to phoneName
        links.filter { it.platform == "windows" }.forEach { urls += "https://${it.host}:${it.port}" to it.name }
        val dir = java.io.File(app.cacheDir, "share").apply { mkdirs() }
        val devices = JSONArray().apply { urls.forEach { (u, n) -> put(JSONObject().put("url", u).put("name", n)) } }.toString().replace("<", "\\u003c")
        val html = app.assets.open("web/launcher-template.html").use { it.readBytes().decodeToString() }.replace("/*CLOUDAX_DEVICES*/[]", devices)
        return java.io.File(dir, "CloudAx.html").apply { writeText(html) }
    }

    /** Wi-Fi name; Android only reveals it with the location permission (and location on). */
    fun wifiName(): String? = runCatching {
        val wm = app.applicationContext.getSystemService(WifiManager::class.java)
        @Suppress("DEPRECATION") wm.connectionInfo?.ssid?.trim('"')?.takeIf { it.isNotBlank() && it != "<unknown ssid>" }
    }.getOrNull()

    // ------------------------------------------------------------ files

    suspend fun list(link: Link, folder: String, path: String): List<Entry> = withContext(Dispatchers.IO) {
        val arr = if (isWeb(link.deviceId)) relay.list(link.deviceId.removePrefix("web~"), folder, path) else agent(link).list(folder, path)
        (0 until arr.length()).map { i ->
            val o = arr.getJSONObject(i)
            Entry(o.getString("name"), o.optString("kind") == "dir", o.optLong("size"), o.optLong("modified"))
        }.sortedWith(compareBy<Entry>({ !it.dir }, { it.name.lowercase() }))
    }

    suspend fun run(link: Link, block: FileOps.() -> Unit) = withContext(Dispatchers.IO) {
        try {
            ops(link).block()
        } catch (e: BrowserRelay.RelayError) {
            throw AgentError(e.message ?: "Failed", e.status)
        }
    }

    private fun addTransfer(t: Transfer): AtomicBoolean {
        val flag = AtomicBoolean(false)
        cancelFlags[t.id] = flag
        _transfers.update { listOf(t) + it }
        return flag
    }

    private fun updateTransfer(id: Long, fn: (Transfer) -> Transfer) =
        _transfers.update { list -> list.map { if (it.id == id) fn(it) else it } }

    fun cancel(id: Long) {
        cancelFlags[id]?.set(true)
    }

    fun clearFinished() = _transfers.update { l -> l.filter { it.state == TState.Running || it.state == TState.Hashing } }

    /** Saves the file to Downloads/CloudAx via MediaStore (no storage permission needed). */
    fun download(link: Link, folder: Folder, parent: String, entry: Entry) {
        val id = nextId++
        val flag = addTransfer(Transfer(id, false, link.name, entry.name, entry.size, 0, TState.Running))
        viewModelScope.launch(Dispatchers.IO) {
            val resolver = app.contentResolver
            val values = ContentValues().apply {
                put(MediaStore.Downloads.DISPLAY_NAME, entry.name)
                put(MediaStore.Downloads.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS + "/CloudAx")
                put(MediaStore.Downloads.IS_PENDING, 1)
            }
            val uri = resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values)
            if (uri == null) {
                updateTransfer(id) { it.copy(state = TState.Failed, error = "Can't create the file in Downloads") }
                return@launch
            }
            try {
                resolver.openOutputStream(uri)!!.use { out ->
                    if (isWeb(link.deviceId)) {
                        val f = relay.fetch(link.deviceId.removePrefix("web~"), folder.id, joinPath(parent, entry.name))
                        try {
                            updateTransfer(id) { it.copy(size = f.length()) }
                            f.inputStream().use { BrowserRelay.copy(it, out) }
                        } finally {
                            f.delete()
                        }
                    } else agent(link).download(folder.id, joinPath(parent, entry.name), out,
                        { done, total -> updateTransfer(id) { it.copy(done = done, size = if (total > 0) total else it.size) } },
                        { flag.get() })
                }
                resolver.update(uri, ContentValues().apply { put(MediaStore.Downloads.IS_PENDING, 0) }, null, null)
                updateTransfer(id) { it.copy(state = TState.Done, done = it.size, note = "Saved to Downloads/CloudAx") }
            } catch (e: Exception) {
                resolver.delete(uri, null, null)
                updateTransfer(id) { it.copy(state = if (flag.get()) TState.Canceled else TState.Failed, error = e.message) }
            }
        }
    }

    /** Hashes each file first, then streams it; the PC rejects it if the SHA-256 doesn't match. */
    fun upload(link: Link, folder: Folder, parent: String, uris: List<Uri>) {
        val resolver = app.contentResolver
        for (uri in uris) {
            var name = "file"
            var size = -1L
            resolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE), null, null, null)?.use { c ->
                if (c.moveToFirst()) {
                    name = c.getString(0) ?: name
                    if (!c.isNull(1)) size = c.getLong(1)
                }
            }
            val id = nextId++
            val flag = addTransfer(Transfer(id, true, link.name, name, maxOf(size, 0), 0, TState.Hashing))
            viewModelScope.launch(Dispatchers.IO) {
                try {
                    if (isWeb(link.deviceId)) {
                        // stage a copy, then the browser pulls it through the relay
                        val f = relay.tempFile()
                        try {
                            resolver.openInputStream(uri)!!.use { input -> f.outputStream().use { BrowserRelay.copy(input, it) } }
                            updateTransfer(id) { it.copy(state = TState.Running, size = f.length()) }
                            relay.store(link.deviceId.removePrefix("web~"), folder.id, parent, name, f)
                        } finally {
                            f.delete()
                        }
                        updateTransfer(id) { it.copy(state = TState.Done, done = it.size, note = "Saved by ${link.name}") }
                        return@launch
                    }
                    val (sha, counted) = resolver.openInputStream(uri)!!.use { sha256(it, flag) }
                    updateTransfer(id) { it.copy(state = TState.Running, size = counted) }
                    resolver.openInputStream(uri)!!.use { input ->
                        agent(link).upload(folder.id, parent, name, counted, sha, input,
                            { done, _ -> updateTransfer(id) { it.copy(done = done) } },
                            { flag.get() })
                    }
                    updateTransfer(id) { it.copy(state = TState.Done, done = it.size, note = "Verified by ${link.name} (SHA-256)") }
                } catch (e: Exception) {
                    updateTransfer(id) { it.copy(state = if (flag.get()) TState.Canceled else TState.Failed, error = e.message) }
                }
            }
        }
    }

    private fun sha256(input: InputStream, cancelled: AtomicBoolean): Pair<String, Long> {
        val md = MessageDigest.getInstance("SHA-256")
        val buf = ByteArray(256 * 1024)
        var total = 0L
        while (true) {
            if (cancelled.get()) throw IOException("Canceled")
            val n = input.read(buf)
            if (n < 0) break
            md.update(buf, 0, n)
            total += n
        }
        return md.digest().joinToString("") { "%02x".format(it) } to total
    }
}

private fun JSONArray?.strings(): List<String> = if (this == null) emptyList() else (0 until length()).map { getString(it) }
