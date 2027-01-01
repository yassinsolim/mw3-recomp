package com.mw2.recomp

import java.io.File
import java.nio.file.Files
import java.nio.file.StandardCopyOption
import java.security.KeyFactory
import java.security.KeyPairGenerator
import java.security.MessageDigest
import java.security.PrivateKey
import java.security.Signature
import java.security.spec.ECGenParameterSpec
import java.security.spec.PKCS8EncodedKeySpec
import java.util.Base64

/**
 * Who this player is to the friends server: a key made on the device, with no
 * account, e-mail or password. The server knows its public half; the player's
 * number (XUID) is made from that, so nobody can claim another's.
 *
 * Every game of this project's on the device is one player: a newly installed
 * one takes the key of one already here (SocialKeyProvider) before it makes
 * its own. Uninstalling them all loses it.
 */
class SocialIdentity private constructor(private val key: PrivateKey, private val point: ByteArray) {

    /** The public key as the server takes it: 04, X and Y, in hexadecimal. */
    val publicKey: String = hex(point)

    /** 0009, then the first six bytes of the public key's SHA-256. */
    val xuid: String = "0009" + hex(MessageDigest.getInstance("SHA-256").digest(point).copyOf(6))

    /**
     * The answer to the server's challenge. [audience] is the server's own
     * name: a server handed this answer cannot use it at another. [purpose]
     * is the text's first line.
     */
    fun sign(audience: String, nonce: String, purpose: String = MW2_SOCIAL): String {
        val signer = Signature.getInstance("SHA256withECDSA")
        signer.initSign(key)
        signer.update("$purpose\n$audience\n$nonce\n$xuid".toByteArray())
        return hex(signer.sign())
    }

    companion object {
        /** What a signature is for: the friends server's sign-in, in its first form and in xenon-live's (PROTOCOL.md there). */
        const val MW2_SOCIAL = "mw2-social-auth-v1"
        const val XENON_LIVE = "xenon-live-auth-v1"
        private const val POINT_SIZE = 65

        /**
         * The key in [file]; else what [sibling] has, else a new one, and
         * [file] then holds it. What [sibling] throws, this throws: nothing is
         * made, and the next try asks again.
         */
        fun load(file: File, sibling: () -> ByteArray?): SocialIdentity {
            if (file.isFile) read(file.readBytes())?.let { return it }
            val bytes = sibling()?.takeIf { read(it) != null } ?: make()
            file.parentFile?.mkdirs()
            // Written beside it first: a key half written is a player lost.
            val whole = File(file.path + ".new")
            whole.writeBytes(bytes)
            // What could not be read may still be somebody: put aside, not written over.
            if (file.isFile) replace(file, File(file.path + ".unreadable"))
            replace(whole, file)
            return checkNotNull(read(bytes))
        }

        /** All or nothing, and it throws: [File.renameTo] only returns false, and on Windows replaces nothing. */
        private fun replace(from: File, to: File) {
            Files.move(from.toPath(), to.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING)
        }

        /** Null for what is no key of ours. */
        fun read(bytes: ByteArray): SocialIdentity? = try {
            val (key, public) = String(bytes, Charsets.US_ASCII).trim().split('\n').map { Base64.getDecoder().decode(it.trim()) }
            // An X.509 public key ends with the point itself.
            val point = public.copyOfRange(public.size - POINT_SIZE, public.size)
            require(point[0] == 4.toByte())
            SocialIdentity(KeyFactory.getInstance("EC").generatePrivate(PKCS8EncodedKeySpec(key)), point)
        } catch (_: Exception) {
            null
        }

        private fun make(): ByteArray {
            val pair = KeyPairGenerator.getInstance("EC").run {
                initialize(ECGenParameterSpec("secp256r1"))
                generateKeyPair()
            }
            val text = Base64.getEncoder()
            return "${text.encodeToString(pair.private.encoded)}\n${text.encodeToString(pair.public.encoded)}\n".toByteArray()
        }

        private fun hex(bytes: ByteArray): String = bytes.joinToString("") { "%02x".format(java.util.Locale.ROOT, it) }
    }
}
