package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Test

/**
 * What CHECK FOR UPDATES says (UpdateCheck). Offline, with GitHub refusing
 * the request (its hourly limit for a phone's address, HTTP 403) or with a
 * server error, the release list was never read, and the launcher still said
 * "This is the newest version." while a newer build could be out.
 */
class UpdateCheckTest {

    @Test
    fun aCheckThatReadTheListAndOfferedNothingSaysUpToDate() {
        assertEquals(UpdateCheck.Said.UP_TO_DATE, UpdateCheck.said(manual = true, offered = false, answered = true))
    }

    @Test
    fun aCheckThatNeverReadTheListDoesNotSayUpToDate() {
        assertEquals(UpdateCheck.Said.NOT_REACHED, UpdateCheck.said(manual = true, offered = false, answered = false))
    }

    @Test
    fun anOfferSaysNothingMore() {
        assertEquals(UpdateCheck.Said.NOTHING, UpdateCheck.said(manual = true, offered = true, answered = true))
    }

    @Test
    fun theCheckAtStartStaysSilent() {
        assertEquals(UpdateCheck.Said.NOTHING, UpdateCheck.said(manual = false, offered = false, answered = false))
        assertEquals(UpdateCheck.Said.NOTHING, UpdateCheck.said(manual = false, offered = false, answered = true))
    }
}
