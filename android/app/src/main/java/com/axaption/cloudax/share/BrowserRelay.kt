package com.axaption.cloudax.share

import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.InputStream
import java.io.OutputStream
import java.security.SecureRandom

/**
 * Folders a paired *browser* (e.g. Chrome on a Chromebox) shares with this phone (protocol 6.3, relay).
 * A browser can't accept connections, so its CloudAx tab keeps asking the phone for work:
 * PUT /relay/shares, GET /relay/next (long-poll), POST /relay/done, PUT/GET /relay/data.
 * The phone's own screens use [list], [control], [fetch] and [store].
 */
class BrowserRelay(private val tempDir: File) {
    data class Share(val id: String, val name: String, val readOnly: Boolean)
    data class Browser(val clientId: String, val clientName: String, val shares: List<Share>, val lastPoll: Long)
    class RelayError(val status: Int, message: String) : Exception(message)

    private class Job(val id: String, val clientId: String, val body: JSONObject, val dataFile: File?) {
        var done = false
        var picked = false
        var errStatus = 0
        var errMsg: String? = null
        var result: Any? = null
        var dataSize = -1L
    }

    private val lock = Object()
    private val browsers = HashMap<String, Browser>()
    private val queues = HashMap<String, ArrayDeque<Job>>()
    private val jobs = HashMap<String, Job>()

    fun online(): List<Browser> = synchronized(lock) {
        val now = System.currentTimeMillis()
        browsers.values.filter { now - it.lastPoll < ONLINE_MS && it.shares.isNotEmpty() }.sortedBy { it.clientName }
    }

    fun forget(clientId: String) = synchronized(lock) { browsers.remove(clientId) }

    // ------------------------------------------------------------ browser side (HTTP)

    fun putShares(clientId: String, clientName: String, body: JSONObject) {
        val arr = body.optJSONArray("folders") ?: JSONArray()
        val shares = (0 until minOf(arr.length(), 50)).mapNotNull { i ->
            val o = arr.optJSONObject(i) ?: return@mapNotNull null
            val id = o.optString("id").take(40)
            if (id.isEmpty() || id.contains('~')) null else Share(id, o.optString("name").take(80), o.optBoolean("readOnly"))
        }
        synchronized(lock) { browsers[clientId] = Browser(clientId, clientName, shares, System.currentTimeMillis()) }
    }

    /** Long-poll: the next job for this browser, or null after 25 s. */
    fun next(clientId: String, clientName: String): JSONObject? = synchronized(lock) {
        touch(clientId, clientName)
        val q = queues.getOrPut(clientId) { ArrayDeque() }
        val until = System.currentTimeMillis() + 25_000
        while (q.isEmpty()) {
            val left = until - System.currentTimeMillis()
            if (left <= 0) break
            lock.wait(left)
        }
        touch(clientId, clientName)
        val j = q.removeFirstOrNull() ?: return null
        j.picked = true
        lock.notifyAll()
        j.body
    }

    private fun touch(clientId: String, clientName: String) {
        val b = browsers[clientId]
        browsers[clientId] = b?.copy(lastPoll = System.currentTimeMillis()) ?: Browser(clientId, clientName, emptyList(), System.currentTimeMillis())
    }

    fun done(clientId: String, body: JSONObject): Boolean = synchronized(lock) {
        val j = jobs[body.optString("id")]?.takeIf { it.clientId == clientId } ?: return false
        if (!body.optBoolean("ok")) {
            j.errStatus = body.optInt("status", 500)
            j.errMsg = body.optString("error").ifBlank { "Failed on the sharing browser" }
        }
        j.result = body.opt("result")
        j.done = true
        lock.notifyAll()
        true
    }

    /** read job: the browser uploads the file here. */
    fun dataPut(clientId: String, id: String, input: InputStream, length: Long): Boolean {
        val j = synchronized(lock) { jobs[id]?.takeIf { it.clientId == clientId } } ?: return false
        val f = j.dataFile ?: return false
        var total = 0L
        f.outputStream().use { out ->
            val buf = ByteArray(256 * 1024)
            while (true) {
                val n = input.read(buf)
                if (n < 0) break
                out.write(buf, 0, n)
                total += n
            }
        }
        if (total != length) throw RelayError(400, "Transfer interrupted")
        synchronized(lock) { j.dataSize = total }
        return true
    }

    /** write job: the browser downloads the file from here. Returns (file, size) or null. */
    fun dataGet(clientId: String, id: String): Pair<File, Long>? = synchronized(lock) {
        val j = jobs[id]?.takeIf { it.clientId == clientId } ?: return null
        val f = j.dataFile ?: return null
        f to f.length()
    }

    // ------------------------------------------------------------ phone side (blocking; call from Dispatchers.IO)

    private fun enqueue(clientId: String, body: JSONObject, dataFile: File? = null): Job {
        val id = "job-" + ByteArray(8).also { SecureRandom().nextBytes(it) }.joinToString("") { "%02x".format(it) }
        body.put("id", id)
        val j = Job(id, clientId, body, dataFile)
        synchronized(lock) {
            jobs[id] = j
            queues.getOrPut(clientId) { ArrayDeque() }.addLast(j)
            lock.notifyAll()
        }
        return j
    }

    private fun await(j: Job, pickupMs: Long, totalMs: Long) {
        synchronized(lock) {
            val start = System.currentTimeMillis()
            while (!j.done && !j.picked) {
                val left = start + pickupMs - System.currentTimeMillis()
                if (left <= 0) break
                lock.wait(left)
            }
            while (j.picked && !j.done) {
                val left = start + totalMs - System.currentTimeMillis()
                if (left <= 0) break
                lock.wait(left)
            }
            jobs.remove(j.id)
            if (!j.done) {
                queues[j.clientId]?.remove(j)
                throw RelayError(504, "The browser sharing this folder didn't answer. Is its CloudAx tab still open?")
            }
            if (j.errMsg != null) throw RelayError(j.errStatus, j.errMsg!!)
        }
    }

    fun list(clientId: String, folder: String, path: String): JSONArray {
        val j = enqueue(clientId, JSONObject().put("op", "list").put("folder", folder).put("path", path))
        await(j, 30_000, 60_000)
        return j.result as? JSONArray ?: JSONArray()
    }

    /** mkdir / rename / move / delete */
    fun control(clientId: String, body: JSONObject) {
        val j = enqueue(clientId, body)
        await(j, 30_000, 60_000)
    }

    /** Fetches a file from the browser into a temp file (caller deletes it). */
    fun fetch(clientId: String, folder: String, path: String): File {
        val f = tempFile()
        val j = enqueue(clientId, JSONObject().put("op", "read").put("folder", folder).put("path", path), f)
        try {
            await(j, 30_000, 30 * 60_000)
        } catch (e: Exception) {
            f.delete()
            throw e
        }
        return f
    }

    /** Sends [src] to the browser, which saves it as parent/name. */
    fun store(clientId: String, folder: String, parent: String, name: String, src: File) {
        val j = enqueue(clientId, JSONObject().put("op", "write").put("folder", folder).put("path", parent).put("name", name).put("size", src.length()), src)
        await(j, 30_000, 30 * 60_000)
    }

    fun tempFile(): File {
        tempDir.mkdirs()
        return File(tempDir, ByteArray(12).also { SecureRandom().nextBytes(it) }.joinToString("") { "%02x".format(it) } + ".tmp")
    }

    fun clearTemp() = tempDir.listFiles()?.forEach { it.delete() }

    companion object {
        const val ONLINE_MS = 40_000L
        fun copy(input: InputStream, out: OutputStream) {
            val buf = ByteArray(256 * 1024)
            while (true) {
                val n = input.read(buf)
                if (n < 0) break
                out.write(buf, 0, n)
            }
        }
    }
}
