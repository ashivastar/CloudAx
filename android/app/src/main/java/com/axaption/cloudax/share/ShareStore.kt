package com.axaption.cloudax.share

import android.content.Context
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import org.json.JSONArray
import org.json.JSONObject
import java.security.MessageDigest
import java.security.SecureRandom
import android.util.Base64

/** A folder on this phone, picked by the user through the system folder picker. */
data class SharedDir(val id: String, val name: String, val uri: String, val readOnly: Boolean)

/** A PC or app allowed to reach this phone's shared folders. */
data class PhoneClient(
    val id: String,
    val name: String,
    val platform: String,
    val fingerprint: String,
    val tokenHash: String, // SHA-256 hex; the token itself is never stored
    val permissions: Set<String>,
    val pairedAt: Long,
    val lastSeen: Long,
)

data class PairCode(val code: String, val expiresAt: Long, val attempts: Int = 0)

/** A device asking to pair without a code (protocol 6.4). Accepted or rejected on this phone. */
data class PairRequest(
    val id: String,            // public, used to answer
    val secret: String,        // known only to the requester
    val name: String,
    val platform: String,
    val fingerprint: String,
    val deviceId: String,
    val ip: String,
    val backPort: Int,         // the requester also lets this phone in (two-way pairing) ...
    val backToken: String?,    // ... with this token
    val createdAt: Long,
    val expiresAt: Long,
    val state: Int = 0,        // 0 pending, 1 accepted, 2 rejected
    val token: String? = null,
    val clientId: String? = null,
)

data class ShareState(
    val enabled: Boolean = false,
    val dirs: List<SharedDir> = emptyList(),
    val clients: List<PhoneClient> = emptyList(),
    val code: PairCode? = null,
    val requests: List<PairRequest> = emptyList(),
    val serverPort: Int = 0,
    val serverError: String? = null,
)

/** Sharing configuration, persisted; thread-safe (the server runs on background threads). */
class ShareStore(context: Context) {
    private val prefs = context.getSharedPreferences("cloudax-share", Context.MODE_PRIVATE)
    private val _state = MutableStateFlow(load())
    val state: StateFlow<ShareState> = _state
    val current get() = _state.value

    @Synchronized
    fun update(persist: Boolean = true, fn: (ShareState) -> ShareState) {
        _state.value = fn(_state.value)
        if (persist) save(_state.value)
    }

    private fun load(): ShareState {
        val dirs = runCatching { JSONArray(prefs.getString("dirs", "[]")) }.getOrElse { JSONArray() }
        val clients = runCatching { JSONArray(prefs.getString("clients", "[]")) }.getOrElse { JSONArray() }
        return ShareState(
            enabled = prefs.getBoolean("enabled", false),
            dirs = (0 until dirs.length()).map { i ->
                val o = dirs.getJSONObject(i)
                SharedDir(o.getString("id"), o.getString("name"), o.getString("uri"), o.optBoolean("readOnly"))
            },
            clients = (0 until clients.length()).map { i ->
                val o = clients.getJSONObject(i)
                val perms = o.optJSONArray("permissions") ?: JSONArray()
                PhoneClient(
                    o.getString("id"), o.optString("name"), o.optString("platform", "windows"), o.optString("fingerprint"),
                    o.getString("tokenHash"), (0 until perms.length()).map { perms.getString(it) }.toSet(),
                    o.optLong("pairedAt"), o.optLong("lastSeen"),
                )
            },
        )
    }

    private fun save(s: ShareState) {
        val dirs = JSONArray()
        s.dirs.forEach { dirs.put(JSONObject().put("id", it.id).put("name", it.name).put("uri", it.uri).put("readOnly", it.readOnly)) }
        val clients = JSONArray()
        s.clients.forEach { c ->
            clients.put(
                JSONObject().put("id", c.id).put("name", c.name).put("platform", c.platform).put("fingerprint", c.fingerprint)
                    .put("tokenHash", c.tokenHash).put("permissions", JSONArray(c.permissions.toList()))
                    .put("pairedAt", c.pairedAt).put("lastSeen", c.lastSeen),
            )
        }
        prefs.edit().putBoolean("enabled", s.enabled).putString("dirs", dirs.toString()).putString("clients", clients.toString()).apply()
    }

    // ------------------------------------------------------------ pairing

    fun newCode(): PairCode {
        val alpha = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"
        val r = SecureRandom()
        val code = PairCode((1..8).map { alpha[r.nextInt(alpha.length)] }.joinToString(""), System.currentTimeMillis() + 5 * 60_000)
        update(persist = false) { it.copy(code = code) }
        return code
    }

    fun cancelCode() = update(persist = false) { it.copy(code = null) }

    /** Checks the code (single use, 5 tries) and registers the client. Returns (client, token) or an error message. */
    @Synchronized
    fun completePairing(codeIn: String, name: String, fingerprint: String, platform: String): Result<Pair<PhoneClient, String>> {
        val code = codeIn.uppercase().filter { it.isLetterOrDigit() }
        val c = current.code
        if (c == null || System.currentTimeMillis() > c.expiresAt) {
            update(persist = false) { it.copy(code = null) }
            return Result.failure(IllegalStateException("No active pairing code. Create one in CloudAx on the phone (Share tab)."))
        }
        if (!MessageDigest.isEqual(code.toByteArray(), c.code.toByteArray())) {
            val attempts = c.attempts + 1
            update(persist = false) { it.copy(code = if (attempts >= 5) null else c.copy(attempts = attempts)) }
            return Result.failure(IllegalArgumentException(if (attempts >= 5) "Too many wrong attempts. Create a new code on the phone." else "Wrong pairing code."))
        }
        val (client, token) = newClient(name, fingerprint, platform)
        update { it.copy(code = null, clients = it.clients.filterNot { c -> c.fingerprint.isNotBlank() && c.fingerprint == client.fingerprint } + client) }
        return Result.success(client to token)
    }

    private fun newClient(name: String, fingerprint: String, platform: String): Pair<PhoneClient, String> {
        val token = randomToken(32)
        val now = System.currentTimeMillis()
        val client = PhoneClient(
            id = "cli-" + ByteArray(6).also { SecureRandom().nextBytes(it) }.joinToString("") { "%02x".format(it) },
            name = name.ifBlank { "PC" }.take(80),
            platform = if (platform in setOf("windows", "android", "chromeos")) platform else "web",
            fingerprint = fingerprint.take(64),
            tokenHash = sha256Hex(token),
            // Read-only by default; upload/delete are granted on the phone.
            permissions = setOf("files.read", "diagnostics"),
            pairedAt = now,
            lastSeen = now,
        )
        return client to token
    }

    // ------------------------------------------------------------ pairing requests (no code)

    private fun prune(s: ShareState): ShareState {
        val now = System.currentTimeMillis()
        return s.copy(requests = s.requests.filter { now <= it.expiresAt })
    }

    /** Returns the secret the requester polls with. */
    @Synchronized
    fun addRequest(name: String, platform: String, fingerprint: String, deviceId: String, ip: String, backPort: Int, backToken: String?): Result<String> {
        val clean = { s: String, n: Int -> s.filter { it >= ' ' && it != '\u007f' }.take(n) }
        val nm = clean(name, 80)
        val fp = clean(fingerprint, 64)
        if (nm.isBlank() || fp.length < 8) return Result.failure(IllegalArgumentException("name and fingerprint are required"))
        if (fp == com.axaption.cloudax.core.Identity.fingerprint) return Result.failure(IllegalArgumentException("A device can't pair with itself"))
        var s = prune(current)
        s = s.copy(requests = s.requests.filterNot { it.state == 0 && it.fingerprint == fp })
        if (s.requests.count { it.state == 0 } >= 5) return Result.failure(IllegalStateException("This phone already has 5 pairing requests waiting. Try again in a couple of minutes."))
        val now = System.currentTimeMillis()
        val r = PairRequest(
            id = "req-" + randomToken(6), secret = randomToken(24), name = nm,
            platform = if (platform in setOf("windows", "android", "chromeos")) platform else "web",
            fingerprint = fp, deviceId = clean(deviceId, 64), ip = ip, backPort = backPort, backToken = backToken,
            createdAt = now, expiresAt = now + 120_000,
        )
        update(persist = false) { s.copy(requests = s.requests + r) }
        return Result.success(r.secret)
    }

    /** Accepts or rejects; on accept registers the client and returns the request (for two-way pairing). */
    @Synchronized
    fun answer(id: String, accept: Boolean): Result<PairRequest> {
        val s = prune(current)
        val r = s.requests.find { it.id == id } ?: return Result.failure(IllegalStateException("That request has expired."))
        if (r.state != 0) return Result.failure(IllegalStateException("This request was already answered."))
        if (!accept) {
            update(persist = false) { st -> st.copy(requests = st.requests.map { if (it.id == id) it.copy(state = 2) else it }) }
            return Result.success(r.copy(state = 2))
        }
        val (client, token) = newClient(r.name, r.fingerprint, r.platform)
        val done = r.copy(state = 1, token = token, clientId = client.id, expiresAt = System.currentTimeMillis() + 120_000)
        update { st -> st.copy(clients = st.clients.filterNot { it.fingerprint == client.fingerprint } + client, requests = st.requests.map { if (it.id == id) done else it }) }
        return Result.success(done)
    }

    /** What the requester sees when it polls; accepted/rejected answers are handed out once. */
    @Synchronized
    fun collect(secret: String): Pair<PairRequest, PhoneClient?>? {
        val s = prune(current)
        val r = s.requests.find { MessageDigest.isEqual(it.secret.toByteArray(), secret.toByteArray()) } ?: return null
        if (r.state != 0) update(persist = false) { st -> st.copy(requests = st.requests.filter { it.id != r.id }) }
        return r to s.clients.find { it.id == r.clientId }
    }

    // ------------------------------------------------------------ clients reserved for a device this phone asked (two-way pairing)

    private val reserved = HashMap<String, Pair<PhoneClient, Long>>() // token hash -> client, expiry

    @Synchronized
    fun reserve(name: String, fingerprint: String, platform: String): String {
        val (client, token) = newClient(name, fingerprint, platform)
        val now = System.currentTimeMillis()
        reserved.entries.removeIf { it.value.second < now }
        reserved[client.tokenHash] = client to now + 180_000
        return token
    }

    @Synchronized
    fun activate(token: String, keep: Boolean) {
        val c = reserved.remove(sha256Hex(token))?.first ?: return
        if (keep) update { s -> s.copy(clients = s.clients.filterNot { it.fingerprint == c.fingerprint } + c) }
    }

    fun clientForToken(token: String): PhoneClient? {
        val h = sha256Hex(token)
        return current.clients.find { MessageDigest.isEqual(it.tokenHash.toByteArray(), h.toByteArray()) }
    }

    fun touch(id: String) = update(persist = false) { s -> s.copy(clients = s.clients.map { if (it.id == id) it.copy(lastSeen = System.currentTimeMillis()) else it }) }

    companion object {
        fun randomToken(bytes: Int): String =
            Base64.encodeToString(ByteArray(bytes).also { SecureRandom().nextBytes(it) }, Base64.URL_SAFE or Base64.NO_WRAP or Base64.NO_PADDING)
        fun sha256Hex(s: String): String = MessageDigest.getInstance("SHA-256").digest(s.toByteArray()).joinToString("") { "%02x".format(it) }
    }
}
