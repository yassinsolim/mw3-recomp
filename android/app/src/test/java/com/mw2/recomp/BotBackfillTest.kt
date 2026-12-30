package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Test

/** What a run is given for "Backfill empty online lobbies with bots" (read by runtime/bot_backfill.cpp). */
class BotBackfillTest {
    @Test
    fun theUsualIsLeftToTheRuntimeAndSoToAnEnvFile() =
        assertEquals(listOf("MW2_BACKFILL" to "", "MW2_BACKFILL_PLAYERS" to ""), BotBackfill.forRun(true, BotBackfill.USUAL))

    @Test
    fun offAndAnotherNumberAreSaid() =
        assertEquals(listOf("MW2_BACKFILL" to "0", "MW2_BACKFILL_PLAYERS" to "10"), BotBackfill.forRun(false, 10))
}
