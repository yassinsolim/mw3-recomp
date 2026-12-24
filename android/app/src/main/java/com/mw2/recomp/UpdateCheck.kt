package com.mw2.recomp

/**
 * What the launcher says once its update check is over (MainActivity.checkForUpdates).
 *
 * The check made at start says nothing unless it offers a release. A check
 * the player asks for (CHECK FOR UPDATES) says the app is the newest version
 * when the release list was read and no release was offered, and that the
 * releases could not be reached when the list was never read.
 */
object UpdateCheck {
    enum class Said { NOTHING, UP_TO_DATE, NOT_REACHED }

    /**
     * [manual]: the player asked for the check. [offered]: a newer release was
     * offered. [answered]: the release list was fetched and read to its end.
     */
    fun said(manual: Boolean, offered: Boolean, answered: Boolean): Said = when {
        !manual || offered -> Said.NOTHING
        // Only a list read to its end says no newer release is out; offline,
        // refused (HTTP 403: GitHub's hourly limit) or a server error says nothing of it.
        answered -> Said.UP_TO_DATE
        else -> Said.NOT_REACHED
    }
}
