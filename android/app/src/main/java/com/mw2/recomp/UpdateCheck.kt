package com.mw2.recomp

/**
 * What the launcher says once its update check is over (MainActivity.checkForUpdates).
 *
 * The check made at start says nothing unless it offers a release. A check
 * the player asks for (CHECK FOR UPDATES) says the app is the newest version
 * when no release was offered.
 */
object UpdateCheck {
    enum class Said { NOTHING, UP_TO_DATE, NOT_REACHED }

    /**
     * [manual]: the player asked for the check. [offered]: a newer release was
     * offered. [answered]: the release list was fetched and read to its end.
     */
    @Suppress("UNUSED_PARAMETER")
    fun said(manual: Boolean, offered: Boolean, answered: Boolean): Said =
        if (manual && !offered) Said.UP_TO_DATE else Said.NOTHING
}
