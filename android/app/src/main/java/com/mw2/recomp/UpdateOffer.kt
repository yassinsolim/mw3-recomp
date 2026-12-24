package com.mw2.recomp

/**
 * Whether the launcher's update check offers a release: the newest one whose
 * asset is this app's, given the version installed, the tag the player said
 * to skip, and the one already being fetched.
 */
object UpdateOffer {
    fun offers(
        code: Int,
        installed: Int,
        tag: String,
        skippedTag: String,
        pendingCode: Int?,
        manual: Boolean,
    ): Boolean =
        code > installed && tag.isNotEmpty() && tag != skippedTag &&
            (manual || pendingCode != code)
}
