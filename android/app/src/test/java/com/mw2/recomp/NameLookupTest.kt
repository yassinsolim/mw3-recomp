package com.mw2.recomp

import java.net.ConnectException
import java.net.InetAddress
import java.net.SocketTimeoutException
import java.net.UnknownHostException
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test

/**
 * The bounded name lookup (NameLookup.kt) the driver catalog's and the drivers'
 * fetches begin with: a Wi-Fi that carried nothing held the first start's driver
 * pass 40 to 57 seconds in the system's lookup, which has no timeout to set.
 */
class NameLookupTest {

    private val loopback = InetAddress.getByAddress(byteArrayOf(127, 0, 0, 1))

    @Test
    fun aNameThatAnswersIsReturnedAtOnce() {
        val begun = System.nanoTime()
        assertEquals(loopback, NameLookup.resolve("relay.test", 5_000) { loopback })
        assertTrue("took ${(System.nanoTime() - begun) / 1_000_000} ms", System.nanoTime() - begun < 2_000_000_000L)
    }

    @Test
    fun aNameThatDoesNotComeBackIsGivenUpOnWhenItsTimeIsUp() {
        val held = CountDownLatch(1)
        val begun = System.nanoTime()
        try {
            NameLookup.resolve("relay.test", 300) {
                held.await(30, TimeUnit.SECONDS)
                loopback
            }
            fail("a lookup that has not answered is not an address")
        } catch (down: NameLookup.Down) {
            assertTrue(down.message!!, down.message!!.contains("did not answer"))
        } finally {
            held.countDown()
        }
        val tookMs = (System.nanoTime() - begun) / 1_000_000
        assertTrue("took $tookMs ms: the wait is the time it was given, not the lookup's own", tookMs in 250..5_000)
    }

    @Test
    fun aNameThatHasNoAddressIsDownAtOnce() {
        val begun = System.nanoTime()
        try {
            NameLookup.resolve("nowhere.test", 5_000) { throw UnknownHostException(it) }
            fail("no address is an error")
        } catch (down: NameLookup.Down) {
            assertTrue(down.message!!, down.message!!.contains("no address"))
        }
        assertTrue("took ${(System.nanoTime() - begun) / 1_000_000} ms", System.nanoTime() - begun < 2_000_000_000L)
    }

    @Test
    fun theLookupThatWasGivenUpOnIsLeftToEndAsADaemon() {
        // The system's lookup cannot be interrupted: this one does not mind it either.
        val release = java.util.concurrent.atomic.AtomicBoolean(false)
        // The thread of this lookup and of no other. The lookups of the tests before this one may still be ending:
        // counted by their name before and after, one of them gone in between made this test fail by its timing.
        val lookup = java.util.concurrent.atomic.AtomicReference<Thread>()
        val begun = CountDownLatch(1)
        try {
            try {
                NameLookup.resolve("relay.test", 100) {
                    lookup.set(Thread.currentThread())
                    begun.countDown()
                    while (!release.get()) {
                        try {
                            Thread.sleep(10)
                        } catch (_: InterruptedException) {
                        }
                    }
                    loopback
                }
                fail("not an address")
            } catch (_: NameLookup.Down) {
            }
            assertTrue("the lookup began", begun.await(10, TimeUnit.SECONDS))
            val thread = lookup.get()
            assertEquals("name-lookup", thread.name)
            assertTrue("given up on, it is still out", thread.isAlive)
            assertTrue("it is a daemon: it does not keep the process", thread.isDaemon)
        } finally {
            release.set(true)
        }
    }

    @Test
    fun onlyTheNetworkNotAnsweringIsDown() {
        assertTrue(NameLookup.down(NameLookup.Down("x")))
        assertTrue(NameLookup.down(UnknownHostException("x")))
        assertTrue(NameLookup.down(SocketTimeoutException("x")))
        assertTrue(NameLookup.down(ConnectException("x")))
        // A server that answered and said no is not a network that is down.
        assertFalse(NameLookup.down(java.io.IOException("the server answered 404")))
        assertFalse(NameLookup.down(java.io.FileNotFoundException("the file is not the catalog's")))
    }
}
