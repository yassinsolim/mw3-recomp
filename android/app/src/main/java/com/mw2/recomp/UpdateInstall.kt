package com.mw2.recomp

import android.app.DownloadManager
import android.content.Context
import android.content.Intent
import android.net.Uri

/**
 * Taking a downloaded update to the system's installer, and finding it again
 * when the launcher that asked for it is gone.
 *
 * Four things in the launcher's update (MainActivity) were left to chance:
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
 *    not allowed to install. The request is kept in [Prefs.pendingUpdate], and
 *    [resume] says what the launcher does with it when it comes back.
 *  - The installer was opened from wherever the launcher was when the download
 *    ended. From the background Android 10 and later refuses that launch without
 *    a word, and some makers' systems block it by default (Xiaomi's pop-ups from
 *    the background): the id was gone by then, so the update was lost. The
 *    installer is opened only while the launcher is in front; if the download
 *    ended while it was not, the request stays and the launcher's next
 *    `onResume` does it.
 *  - Nothing said the file was whole. The release's asset says its size, and a
 *    download that came short is told to the player, not handed to the
 *    installer ([sizeMatches]).
 *
 * The permission to install apps from this app, asked for in the system's own
 * screen, is waited for with the same request, its download id still -1: on
 * Android 11 turning it on ends the app's process, and the address of the
 * download, kept in a variable, went with it.
 */
object UpdateInstall {

    /** The one action the system's package installer answers and no file manager does. */
    @Suppress("DEPRECATION")
    const val INSTALL_ACTION: String = Intent.ACTION_INSTALL_PACKAGE

    const val PACKAGE_TYPE = "application/vnd.android.package-archive"

    /**
     * An update the player asked for, kept until it is installed or let go of.
     *
     * @property url where the release's apk is, to ask for the download again once the permission to install is given.
     * @property code the release's version code, what Android compares: the installer is not opened for a version that is
     *   there already (the player may have installed it another way, from the system's "Download complete" notice).
     * @property size the release asset's size in bytes, 0 where the release does not say.
     * @property downloadId the download manager's id of the download, -1 while the download has not been asked for.
     */
    data class Request(val url: String, val code: Int, val size: Long, val downloadId: Long = -1) {
        /** One line for [Prefs]: the address last, as it is the one part that may hold any character. */
        fun encode(): String = "$downloadId|$code|$size|$url"

        companion object {
            fun decode(text: String?): Request? {
                val parts = text?.split('|', limit = 4) ?: return null
                if (parts.size != 4 || parts[3].isEmpty()) return null
                return Request(
                    parts[3],
                    parts[1].toIntOrNull() ?: return null,
                    parts[2].toLongOrNull() ?: return null,
                    parts[0].toLongOrNull() ?: return null,
                )
            }
        }
    }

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

        /** This version, or a newer one, is installed already: nothing to do but forget the request. */
        INSTALLED,
    }

    /** [status] is the download manager's own (`COLUMN_STATUS`), or null for a download it does not know. */
    fun outcome(status: Int?): Outcome = when (status) {
        DownloadManager.STATUS_SUCCESSFUL -> Outcome.INSTALL
        DownloadManager.STATUS_PENDING, DownloadManager.STATUS_RUNNING, DownloadManager.STATUS_PAUSED -> Outcome.WAIT
        DownloadManager.STATUS_FAILED -> Outcome.FAILED
        else -> Outcome.GONE
    }

    /** Whether the app of version code [installed] is [request]'s version or a newer one. */
    fun isInstalled(request: Request, installed: Int): Boolean = request.code in 1..installed

    /** What the launcher does with [request] when it is in front: [installed] is its own version code, [status] the download's. */
    fun resume(request: Request, installed: Int, status: Int?): Outcome =
        if (isInstalled(request, installed)) Outcome.INSTALLED else outcome(status)

    /** The file is the size the release says, or the release says none ([expected] 0 or less). */
    fun sizeMatches(expected: Long, actual: Long): Boolean = expected <= 0 || expected == actual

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

    /** The length of the file [uri] (a finished download's) stands for, or -1 where it cannot be opened. */
    fun fileSize(context: Context, uri: Uri): Long = try {
        context.contentResolver.openFileDescriptor(uri, "r")?.use { it.statSize } ?: -1L
    } catch (_: java.io.IOException) {
        -1L
    } catch (_: RuntimeException) {
        -1L
    }

    /** The download manager lets go of download [id] and deletes what it fetched. */
    fun discard(context: Context, id: Long) {
        try {
            (context.getSystemService(Context.DOWNLOAD_SERVICE) as DownloadManager).remove(id)
        } catch (_: RuntimeException) {
        }
    }
}
