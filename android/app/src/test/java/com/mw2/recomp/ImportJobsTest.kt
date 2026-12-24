package com.mw2.recomp

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.ByteArrayInputStream

/**
 * Two cloud documents copied in at once, as Advanced Warfare's picker allows
 * (both discs chosen together): the small install disc's copy ends first and
 * must not stop the game disc's, and cancelling stops both.
 */
class ImportJobsTest {
    private class Watched : ByteArrayInputStream(ByteArray(16)) {
        var closed = false
        override fun close() {
            closed = true
        }
    }

    @Test
    fun oneCopyThatEndsDoesNotStopAnother() {
        val jobs = ImportJobs()
        val installDisc = jobs.start()
        val gameDisc = jobs.start()
        jobs.finish(installDisc)
        assertTrue("the game disc's copy was stopped when the install disc's ended", gameDisc.going)
        assertTrue("the screen stopped being busy while a copy still runs", jobs.busy)
        jobs.finish(gameDisc)
        assertFalse(jobs.busy)
    }

    @Test
    fun cancelStopsEveryCopyAndClosesEveryStream() {
        val jobs = ImportJobs()
        val firstStream = Watched()
        val secondStream = Watched()
        val first = jobs.start().apply { stream = firstStream }
        val second = jobs.start().apply { stream = secondStream }
        jobs.cancelAll()
        assertFalse(first.going)
        assertFalse(second.going)
        assertTrue("the first copy's stream was left open", firstStream.closed)
        assertTrue(secondStream.closed)
    }

    @Test
    fun oneCopyAloneIsBusyUntilItEnds() {
        val jobs = ImportJobs()
        assertFalse(jobs.busy)
        val job = jobs.start()
        assertTrue(jobs.busy && job.going)
        jobs.finish(job)
        assertFalse(jobs.busy)
    }
}
