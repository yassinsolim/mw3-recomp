package com.mw2.recomp

import com.mw2.recomp.PerfOptIn.Verdict
import org.junit.Assert.assertEquals
import org.junit.Test

/**
 * The server check behind the Settings switch for performance reports. A
 * player who turned the switch on and, before the server answered, off again
 * had reports switched on behind the off switch: the late answer saved "yes".
 */
class PerfOptInTest {

    @Test
    fun theAnswerOfTheCheckUnderWayCounts() {
        val optIn = PerfOptIn()
        val check = optIn.begin()
        assertEquals(Verdict.ENABLE, optIn.settle(check, answers = true))
    }

    @Test
    fun aServerThatDoesNotAnswerIsRefused() {
        val optIn = PerfOptIn()
        val check = optIn.begin()
        assertEquals(Verdict.REFUSE, optIn.settle(check, answers = false))
    }

    @Test
    fun anAnswerAfterTheSwitchWasTurnedOffChangesNothing() {
        val optIn = PerfOptIn()
        val check = optIn.begin()
        optIn.cancel()
        assertEquals(Verdict.IGNORE, optIn.settle(check, answers = true))
        assertEquals(Verdict.IGNORE, optIn.settle(check, answers = false))
    }

    @Test
    fun anOlderCheckDoesNotCountOnceTheSwitchWasTurnedOnAgain() {
        val optIn = PerfOptIn()
        val first = optIn.begin()
        optIn.cancel()
        val second = optIn.begin()
        assertEquals(Verdict.IGNORE, optIn.settle(first, answers = false))
        assertEquals(Verdict.ENABLE, optIn.settle(second, answers = true))
    }
}
