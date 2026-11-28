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

data class ShareState(
    val enabled: Boolean = false,
    val dirs: List<SharedDir> = emptyList(),
    val clients: List<PhoneClient> = emptyList(),
    val code: PairCode? = null,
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
        val raw = ByteArray(32).also { SecureRandom().nextBytes(it) }
        val token = Base64.encodeToString(raw, Base64.URL_SAFE or Base64.NO_WRAP or Base64.NO_PADDING)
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
        update { it.copy(code = null, clients = it.clients + client) }
        return Result.success(client to token)
    }

    fun clientForToken(token: String): PhoneClient? {
        val h = sha256Hex(token)
        return current.clients.find { MessageDigest.isEqual(it.tokenHash.toByteArray(), h.toByteArray()) }
    }

    fun touch(id: String) = update(persist = false) { s -> s.copy(clients = s.clients.map { if (it.id == id) it.copy(lastSeen = System.currentTimeMillis()) else it }) }

    companion object {
        fun sha256Hex(s: String): String = MessageDigest.getInstance("SHA-256").digest(s.toByteArray()).joinToString("") { "%02x".format(it) }
    }
}
