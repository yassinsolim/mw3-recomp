package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Test

class BotClassPoolTest {
    @Test
    fun mw2DefaultsToExcludingRiotShield() {
        assertEquals(BotClassPool.NO_RIOT_SHIELD, BotClassPool.defaultFor(isMw2 = true))
        assertEquals(BotClassPool.NO_RIOT_SHIELD, BotClassPool.forRun(null, isMw2 = true))
        assertEquals(0, BotClassPool.place(null, isMw2 = true))
    }

    @Test
    fun otherTitlesDefaultToAllClasses() {
        assertEquals(BotClassPool.ALL, BotClassPool.defaultFor(isMw2 = false))
        assertEquals(BotClassPool.ALL, BotClassPool.forRun(null, isMw2 = false))
        assertEquals(0, BotClassPool.place(null, isMw2 = false))
    }

    @Test
    fun pinnedAndAllStopsRoundTrip() {
        for (isMw2 in listOf(true, false)) {
            val stops = BotClassPool.stops(isMw2)
            stops.forEachIndexed { index, code ->
                assertEquals(code, BotClassPool.forRun(code, isMw2))
                assertEquals(index, BotClassPool.place(code, isMw2))
            }
        }
    }

    @Test
    fun invalidOrUnsupportedSavedValuesFallBackToDefault() {
        assertEquals(BotClassPool.ALL, BotClassPool.forRun("!5", isMw2 = false))
        assertEquals(BotClassPool.NO_RIOT_SHIELD, BotClassPool.forRun("9", isMw2 = true))
        assertEquals(BotClassPool.ALL, BotClassPool.forRun("bogus", isMw2 = false))
    }
}
