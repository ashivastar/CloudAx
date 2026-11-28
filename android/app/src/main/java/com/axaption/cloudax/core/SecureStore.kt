package com.axaption.cloudax.core

import android.content.Context
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import org.json.JSONArray
import org.json.JSONObject
import java.security.KeyStore
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

/** A PC (or other device) this phone is paired with. */
data class Link(
    val deviceId: String,
    val name: String,
    val platform: String,
    val host: String,
    val port: Int,
    val fingerprint: String,
    val token: String,
    val pairedAt: Long,
)

/**
 * Stores paired devices. Bearer tokens are encrypted with an AES-256-GCM key
 * kept in the Android Keystore, so a copy of the app's files is useless alone.
 */
class SecureStore(context: Context) {
    private val prefs = context.getSharedPreferences("cloudax", Context.MODE_PRIVATE)

    private fun key(): SecretKey {
        val ks = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        (ks.getKey(TOKEN_KEY, null) as? SecretKey)?.let { return it }
        val gen = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore")
        gen.init(
            KeyGenParameterSpec.Builder(TOKEN_KEY, KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .build(),
        )
        return gen.generateKey()
    }

    private fun encrypt(plain: String): String {
        val c = Cipher.getInstance("AES/GCM/NoPadding")
        c.init(Cipher.ENCRYPT_MODE, key())
        val out = c.iv + c.doFinal(plain.toByteArray())
        return Base64.encodeToString(out, Base64.NO_WRAP)
    }

    private fun decrypt(enc: String): String? = runCatching {
        val raw = Base64.decode(enc, Base64.NO_WRAP)
        val c = Cipher.getInstance("AES/GCM/NoPadding")
        c.init(Cipher.DECRYPT_MODE, key(), GCMParameterSpec(128, raw, 0, 12))
        String(c.doFinal(raw, 12, raw.size - 12))
    }.getOrNull()

    fun loadLinks(): List<Link> {
        val arr = runCatching { JSONArray(prefs.getString("links", "[]")) }.getOrElse { JSONArray() }
        return (0 until arr.length()).mapNotNull { i ->
            val o = arr.getJSONObject(i)
            val token = decrypt(o.optString("token")) ?: return@mapNotNull null
            Link(
                deviceId = o.getString("deviceId"),
                name = o.optString("name"),
                platform = o.optString("platform", "windows"),
                host = o.getString("host"),
                port = o.getInt("port"),
                fingerprint = o.getString("fingerprint"),
                token = token,
                pairedAt = o.optLong("pairedAt"),
            )
        }
    }

    fun saveLinks(links: List<Link>) {
        val arr = JSONArray()
        links.forEach { l ->
            arr.put(
                JSONObject()
                    .put("deviceId", l.deviceId).put("name", l.name).put("platform", l.platform)
                    .put("host", l.host).put("port", l.port).put("fingerprint", l.fingerprint)
                    .put("token", encrypt(l.token)).put("pairedAt", l.pairedAt),
            )
        }
        prefs.edit().putString("links", arr.toString()).apply()
    }

    companion object {
        private const val TOKEN_KEY = "cloudax-token-key-v1"
    }
}
