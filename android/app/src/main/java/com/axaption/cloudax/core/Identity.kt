package com.axaption.cloudax.core

import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import java.security.KeyPairGenerator
import java.security.KeyStore
import java.security.MessageDigest
import java.security.PublicKey
import java.security.spec.ECGenParameterSpec

/**
 * This phone's CloudAx identity: an EC P-256 key pair in the Android Keystore
 * (hardware-backed where available). The private key never leaves the Keystore.
 * Fingerprint = first 16 bytes of SHA-256(SubjectPublicKeyInfo), hex in groups
 * of 4 — the same format the Windows app and the web panel use.
 */
object Identity {
    private const val ALIAS = "cloudax-device-identity-v1"

    val publicKey: PublicKey by lazy {
        val ks = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        if (!ks.containsAlias(ALIAS)) {
            val gen = KeyPairGenerator.getInstance(KeyProperties.KEY_ALGORITHM_EC, "AndroidKeyStore")
            gen.initialize(
                KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_SIGN or KeyProperties.PURPOSE_VERIFY)
                    .setAlgorithmParameterSpec(ECGenParameterSpec("secp256r1"))
                    .setDigests(KeyProperties.DIGEST_SHA256)
                    .build(),
            )
            gen.generateKeyPair()
        }
        ks.getCertificate(ALIAS).publicKey
    }

    val fingerprint: String by lazy { fingerprintOf(publicKey.encoded) }

    /** Short, stable id derived from the key, like the Windows app's "dev-…". */
    val deviceId: String by lazy { "dev-" + fingerprint.replace("-", "").take(16).lowercase() }

    fun fingerprintOf(spki: ByteArray): String {
        val h = MessageDigest.getInstance("SHA-256").digest(spki).copyOf(16)
        return h.joinToString("") { "%02X".format(it) }.chunked(4).joinToString("-")
    }
}
