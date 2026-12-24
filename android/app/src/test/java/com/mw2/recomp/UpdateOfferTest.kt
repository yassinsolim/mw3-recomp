package com.mw2.recomp

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * When the launcher's update check offers a release (UpdateOffer). A player
 * who chose "Skip this version" and later asked for a check from Settings was
 * told the app is up to date while a newer build was out.
 */
class UpdateOfferTest {

    @Test
    fun aNewerReleaseIsOffered() {
        assertTrue(UpdateOffer.offers(code = 20, installed = 10, tag = "v2", skippedTag = "", pendingCode = null, manual = false))
    }

    @Test
    fun theInstalledOrAnOlderReleaseIsNot() {
        assertFalse(UpdateOffer.offers(code = 10, installed = 10, tag = "v1", skippedTag = "", pendingCode = null, manual = true))
        assertFalse(UpdateOffer.offers(code = 9, installed = 10, tag = "v0", skippedTag = "", pendingCode = null, manual = true))
    }

    @Test
    fun aReleaseWithNoTagIsNot() {
        assertFalse(UpdateOffer.offers(code = 20, installed = 10, tag = "", skippedTag = "", pendingCode = null, manual = true))
    }

    @Test
    fun aSkippedVersionIsNotOfferedByItself() {
        assertFalse(UpdateOffer.offers(code = 20, installed = 10, tag = "v2", skippedTag = "v2", pendingCode = null, manual = false))
    }

    @Test
    fun aSkippedVersionIsOfferedWhenThePlayerAsks() {
        assertTrue(UpdateOffer.offers(code = 20, installed = 10, tag = "v2", skippedTag = "v2", pendingCode = null, manual = true))
    }

    @Test
    fun aReleaseBeingFetchedIsNotOfferedAgainByItself() {
        assertFalse(UpdateOffer.offers(code = 20, installed = 10, tag = "v2", skippedTag = "", pendingCode = 20, manual = false))
        assertTrue(UpdateOffer.offers(code = 20, installed = 10, tag = "v2", skippedTag = "", pendingCode = 20, manual = true))
    }
}
