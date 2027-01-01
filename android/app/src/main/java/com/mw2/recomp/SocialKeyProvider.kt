package com.mw2.recomp

import android.content.ContentProvider
import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.database.Cursor
import android.net.Uri
import android.os.Binder
import android.os.Bundle
import java.io.File
import java.io.IOException

/**
 * Gives this player's key (SocialIdentity) to this project's other games on
 * the device, so that a player has one name and one list of friends in all of
 * them. Only to an app signed with the same certificate as this one: anyone
 * else is refused, and so is every other thing a provider can be asked.
 */
class SocialKeyProvider : ContentProvider() {

    override fun onCreate(): Boolean = true

    override fun call(method: String, arg: String?, extras: Bundle?): Bundle? {
        val context = context ?: return null
        if (method != METHOD || !sameSigner(context, Binder.getCallingUid())) return null
        val file = keyFile(context)
        // An empty answer says there is none yet; no answer is another matter (fromSibling).
        return Bundle().apply { if (file.isFile) putByteArray(METHOD, file.readBytes()) }
    }

    override fun query(uri: Uri, projection: Array<String>?, selection: String?, args: Array<String>?, order: String?): Cursor? = null
    override fun getType(uri: Uri): String? = null
    override fun insert(uri: Uri, values: ContentValues?): Uri? = null
    override fun delete(uri: Uri, selection: String?, args: Array<String>?): Int = 0
    override fun update(uri: Uri, values: ContentValues?, selection: String?, args: Array<String>?): Int = 0

    companion object {
        private const val ACTION = "com.mw2.recomp.SOCIAL_KEY"
        private const val METHOD = "key"

        fun keyFile(context: Context): File = File(context.filesDir, "social/key")

        /** This player, for SocialSession. A game that never answers is asked three times, and then not waited for. */
        fun identity(context: Context): () -> SocialIdentity {
            var asked = 0
            return { SocialIdentity.load(keyFile(context)) { fromSibling(context, patient = ++asked <= 3) } }
        }

        /**
         * The key of another game of this project's here that has one, or null.
         * A game that is there and does not answer (it is being updated) may
         * have one: [patient], that is an IOException, for a player who makes a
         * second key is two players for good. Not patient, it is passed over:
         * some phones never let one app start another.
         */
        fun fromSibling(context: Context, patient: Boolean): ByteArray? {
            var silent: String? = null
            for (found in context.packageManager.queryIntentContentProviders(Intent(ACTION), 0)) {
                val other = found.providerInfo ?: continue
                // A stranger's app may offer a key too: this player would then be whoever made it.
                if (other.packageName == context.packageName || !sameSigner(context, other.applicationInfo.uid)) continue
                val answer = try {
                    context.contentResolver.call(Uri.parse("content://${other.authority}"), METHOD, null, null)
                } catch (_: Exception) {
                    null
                }
                if (answer == null) silent = other.packageName
                answer?.getByteArray(METHOD)?.let { return it }
            }
            if (patient && silent != null) throw IOException("$silent did not say whether it has the player's key")
            return null
        }

        private fun sameSigner(context: Context, uid: Int): Boolean =
            context.packageManager.checkSignatures(uid, context.applicationInfo.uid) == PackageManager.SIGNATURE_MATCH
    }
}
