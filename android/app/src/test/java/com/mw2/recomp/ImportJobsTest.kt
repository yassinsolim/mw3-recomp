package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.ByteArrayInputStream
import java.io.File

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

    private val gb = 1L shl 30

    @Test
    fun aSecondDocumentDoesNotCountSpaceTheFirstStillNeeds() {
        // Both discs chosen together, 10 GB free: the game disc's 7 GB copy
        // runs, so a second 7 GB copy cannot fit beside it and must be
        // refused before it starts, not fail when the drive fills.
        val jobs = ImportJobs()
        val destination = File("unused-folder", "disc2.iso")
        jobs.start(7 * gb)
        assertTrue("a second copy was let start into space the first still needs",
            jobs.room(10 * gb, destination) < 7 * gb)
    }

    @Test
    fun spaceAlreadyWrittenIsNotCountedTwice() {
        // Free space already went down by what the first copy wrote.
        val jobs = ImportJobs()
        val destination = File("unused-folder", "disc2.iso")
        val first = jobs.start(7 * gb)
        first.copied = 5 * gb
        assertEquals(3 * gb, jobs.room(5 * gb, destination))
        jobs.finish(first)
        assertEquals(5 * gb, jobs.room(5 * gb, destination))
    }

    @Test
    fun aDocumentOfUnknownSizeReservesNothing() {
        val jobs = ImportJobs()
        jobs.start(0)
        assertEquals(4 * gb, jobs.room(4 * gb, File("unused-folder", "disc2.iso")))
    }
}
