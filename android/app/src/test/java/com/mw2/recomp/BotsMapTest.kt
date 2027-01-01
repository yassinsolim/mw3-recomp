package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Black Ops' and Black Ops II's bots match starts on the map the run names, else on Nuketown or Raid
 * (runtime/bo1_bots.cpp), before the title's menus can be used. Every way into the multiplayer with bots on asks
 * for the map first (bo1-recomp#7): the launcher's entry, the app's own start, and the campaign's menu, whose run
 * comes with the campaign's launch data and no level.
 */
class BotsMapTest {
    private val multiplayer = RunRequest(Title.MULTIPLAYER, "")

    @Test
    fun theMultiplayerWithBotsAndNoMapAsks() = assertTrue(BotsMap.asks(multiplayer, 6, BotsMap.BLACK_OPS, bo2 = false))

    @Test
    fun withoutBotsTheMenusComeAsUsual() = assertFalse(BotsMap.asks(multiplayer, 0, BotsMap.BLACK_OPS, bo2 = false))

    @Test
    fun aMapPickedAlreadyIsNotAskedAgain() =
        assertFalse(BotsMap.asks(RunRequest(Title.MULTIPLAYER, "", "mp_array"), 6, BotsMap.BLACK_OPS, bo2 = false))

    @Test
    fun theCampaignIsNoMatch() = assertFalse(BotsMap.asks(RunRequest(Title.CAMPAIGN, ""), 6, BotsMap.BLACK_OPS, bo2 = false))

    @Test
    fun gamesWhoseBotsJoinTheirOwnMatchesNeverAsk() = assertFalse(BotsMap.asks(multiplayer, 6, emptyList(), bo2 = false))

    @Test
    fun blackOpsListsTheDiscsFourteenWithNuketownFirst() = checkList(BotsMap.BLACK_OPS, "mp_nuked")

    @Test
    fun blackOpsIIListsTheDiscsFourteenWithRaidFirst() = checkList(BotsMap.BLACK_OPS_II, "mp_raid")

    @Test
    fun theCampaignsMenuAsksToo() =
        assertTrue(BotsMap.asks(RunRequest(Title.MULTIPLAYER, "0000000b" + "00".repeat(995)), 6, BotsMap.BLACK_OPS_II, bo2 = true))

    @Test
    fun blackOpsIIsZombiesAreNoMatch() =
        assertFalse(BotsMap.asks(RunRequest(Title.MULTIPLAYER, Title.bo2ZombiesLaunchData), 6, BotsMap.BLACK_OPS_II, bo2 = true))

    @Test
    fun theCountOfBotsIsOnlyWhetherThereAreAny() {
        // One bot asks as six do; nothing below one does not.
        assertTrue(BotsMap.asks(multiplayer, 1, BotsMap.BLACK_OPS, bo2 = false))
        assertFalse(BotsMap.asks(multiplayer, 0, BotsMap.BLACK_OPS, bo2 = false))
        assertFalse(BotsMap.asks(multiplayer, -1, BotsMap.BLACK_OPS, bo2 = false))
        // The Zombies' data does not decide for another game's app: that
        // is the bo2 app's (its own test says so with bo2 = true).
        assertTrue(BotsMap.asks(RunRequest(Title.MULTIPLAYER, Title.bo2ZombiesLaunchData), 6, BotsMap.BLACK_OPS, bo2 = false))
    }

    /** Fourteen maps, no name or level twice, the runtime's own map first, and levels it takes into a console line. */
    private fun checkList(maps: List<Pair<String, String>>, runtimes: String) {
        assertEquals(14, maps.size)
        assertEquals(14, maps.map { it.first }.toSet().size)
        assertEquals(14, maps.map { it.second }.toSet().size)
        assertEquals(runtimes, maps.first().second)
        assertTrue(maps.all { (_, level) -> level.startsWith("mp_") && level.all { it.isLetterOrDigit() || it == '_' } })
    }
}
