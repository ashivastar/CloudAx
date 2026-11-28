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
 * It also serves the phone's TLS certificate when sharing folders, so paired
 * PCs pin the same fingerprint shown in the app.
 * Fingerprint = first 16 bytes of SHA-256(SubjectPublicKeyInfo), hex, groups of 4.
 */
object Identity {
    const val ALIAS = "cloudax-device-identity-v2"
    private const val OLD_ALIAS = "cloudax-device-identity-v1" // couldn't sign TLS handshakes (no DIGEST_NONE)

    val publicKey: PublicKey by lazy {
        val ks = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        if (ks.containsAlias(OLD_ALIAS)) ks.deleteEntry(OLD_ALIAS)
        if (!ks.containsAlias(ALIAS)) {
            val gen = KeyPairGenerator.getInstance(KeyProperties.KEY_ALGORITHM_EC, "AndroidKeyStore")
            gen.initialize(
                KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_SIGN or KeyProperties.PURPOSE_VERIFY)
                    .setAlgorithmParameterSpec(ECGenParameterSpec("secp256r1"))
                    // TLS stacks sign a digest they computed themselves, so NONE is required.
                    .setDigests(KeyProperties.DIGEST_NONE, KeyProperties.DIGEST_SHA256, KeyProperties.DIGEST_SHA384, KeyProperties.DIGEST_SHA512)
                    .setCertificateSubject(javax.security.auth.x500.X500Principal("CN=CloudAx Device, O=Axaption"))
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
