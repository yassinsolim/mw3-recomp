package com.mw2.recomp

import java.util.concurrent.Executor
import org.junit.Assert.assertEquals
import org.junit.Test

/** The battery's temperature and the app's memory on the counter's line: what is said, and how often each is read. */
class StatsExtrasTest {
    @Test
    fun aFigureThePhoneDoesNotGiveIsLeftOut() {
        assertEquals(" · BAT 36.5°C · RAM 1420 MB", StatsExtras.format(36.5f, 1420))
        assertEquals(" · RAM 1420 MB", StatsExtras.format(0f, 1420))
        assertEquals(" · BAT 36.5°C", StatsExtras.format(36.5f, 0))
        assertEquals("", StatsExtras.format(0f, 0))
    }

    @Test
    fun theTemperatureIsReadOnceASecondAndTheMemoryOnceInTwo() {
        var temperatures = 0
        var memories = 0
        val extras = StatsExtras({ temperatures++; 30f }, { memories++; 100 }, Executor { it.run() })
        // The counter's tick, twice a second for ten seconds, on a clock that does not start at 0.
        for (tick in 0 until 20) extras.text(5_000_000L + tick * 500L)
        assertEquals(10, temperatures)
        assertEquals(5, memories)
    }

    @Test
    fun theLineWaitsForNoReadAndAFailedOneIsLeftOut() {
        val waiting = ArrayList<Runnable>()
        var fails = false
        val extras = StatsExtras({ if (fails) error("gone") else 41f }, { 900 }, Executor { waiting.add(it) })
        assertEquals("", extras.text(0))
        waiting.forEach { it.run() }
        assertEquals(" · BAT 41.0°C · RAM 900 MB", extras.text(500))
        fails = true
        waiting.clear()
        extras.text(1000)
        waiting.forEach { it.run() }
        assertEquals(" · RAM 900 MB", extras.text(1500))
    }

    @Test
    fun memoryIsTheSecondFigureOfStatmInPages() {
        assertEquals(1024, StatsExtras.residentMb("900000 262144 3000 1 0 5000 0\n", 4096))
        // A phone with 16 KB pages.
        assertEquals(1024, StatsExtras.residentMb("900000 65536 3000 1 0 5000 0\n", 16384))
        assertEquals(0, StatsExtras.residentMb("", 4096))
        assertEquals(0, StatsExtras.residentMb("x y", 4096))
    }
}
