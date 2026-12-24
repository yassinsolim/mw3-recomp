package com.mw2.recomp

/**
 * Whether the launcher's update check offers a release: the newest one whose
 * asset is this app's, given the version installed, the tag the player said
 * to skip, and the one already being fetched.
 *
 * Skip this version and a download under way keep the check made at start
 * from asking again; a check the player asks for ([manual]) offers the newest
 * release all the same, so it never says the app is up to date while a newer
 * build is out.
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
        code > installed && tag.isNotEmpty() &&
            (manual || (tag != skippedTag && pendingCode != code))
}
