package com.mw2.recomp

import android.app.DownloadManager
import android.content.Context
import android.content.Intent
import android.net.Uri

/**
 * Taking a downloaded update to the system's installer, and finding it again
 * when the launcher that asked for it is gone.
 *
 * Two things in the launcher's update (MainActivity) were left to chance:
 *
 *  - The installer was asked for by `ACTION_VIEW` on a package archive, which
 *    every app that opens such a file answers too: on the AYN Thor, with a file
 *    manager, an archive viewer and a terminal on it, the update asked "Open
 *    with" and offered those three beside the package installer, and a
 *    player who picks one of them (or "Always") never sees the install.
 *    [installIntent] names the action only the installer answers.
 *  - The id of the download was kept in a variable. The launcher's process is
 *    often ended under a run for its memory, and a launcher made again knew of
 *    no download: what finished meanwhile sat in Downloads, with the system's
 *    own notice, which opens the file as a different source that the player has
 *    not allowed to install. The id is kept in [Prefs.pendingUpdateDownload],
 *    and [outcome] says what the launcher does with it when it comes back.
 */
object UpdateInstall {

    /** The one action the system's package installer answers and no file manager does. */
    @Suppress("DEPRECATION")
    const val INSTALL_ACTION: String = Intent.ACTION_INSTALL_PACKAGE

    const val PACKAGE_TYPE = "application/vnd.android.package-archive"

    /** What the launcher does with a download it asked for. */
    enum class Outcome {
        /** It finished: take it to the installer. */
        INSTALL,

        /** It is still on its way: the receiver that hears the end of it acts then. */
        WAIT,

        /** The download manager gave it up. */
        FAILED,

        /** The download manager has no such download: the player removed it, or the system did. */
        GONE,
    }

    /** [status] is the download manager's own (`COLUMN_STATUS`), or null for a download it does not know. */
    fun outcome(status: Int?): Outcome = when (status) {
        DownloadManager.STATUS_SUCCESSFUL -> Outcome.INSTALL
        DownloadManager.STATUS_PENDING, DownloadManager.STATUS_RUNNING, DownloadManager.STATUS_PAUSED -> Outcome.WAIT
        DownloadManager.STATUS_FAILED -> Outcome.FAILED
        else -> Outcome.GONE
    }

    /** The intent that opens the system's installer on [uri], readable by it. */
    fun installIntent(uri: Uri): Intent = Intent(INSTALL_ACTION).apply {
        setDataAndType(uri, PACKAGE_TYPE)
        addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_GRANT_READ_URI_PERMISSION)
    }

    /** The older way, for a system that has no activity for [INSTALL_ACTION]. */
    fun viewIntent(uri: Uri): Intent = Intent(Intent.ACTION_VIEW).apply {
        setDataAndType(uri, PACKAGE_TYPE)
        addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_GRANT_READ_URI_PERMISSION)
    }

    /** The download's status and the reason the manager gives with it, or null when it knows no such download. Reads a database: not for a hot path. */
    fun query(context: Context, id: Long): Pair<Int, Int>? = try {
        val manager = context.getSystemService(Context.DOWNLOAD_SERVICE) as DownloadManager
        manager.query(DownloadManager.Query().setFilterById(id)).use { cursor ->
            if (!cursor.moveToFirst()) {
                null
            } else {
                cursor.getInt(cursor.getColumnIndexOrThrow(DownloadManager.COLUMN_STATUS)) to
                    cursor.getInt(cursor.getColumnIndexOrThrow(DownloadManager.COLUMN_REASON))
            }
        }
    } catch (_: RuntimeException) {
        null
    }
}
