package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * The one-time warning that a second controller makes a run split-screen
 * (MainActivity.startGame, warnsOfSplitScreen): since Black Ops' and Black Ops
 * II's bots matches ask for their map first (BotsMap), they are started with
 * a level, and a level used to mean a map pack's, started for one player.
 */
class SplitScreenWarningTest {

    @Test
    fun aBotsMatchOnThePickedMapIsWarnedOfAsAnyMultiplayerRun() {
        assertTrue(warnsOfSplitScreen(Title.MULTIPLAYER, "mp_crisis", seen = false) { 2 })
        assertTrue(warnsOfSplitScreen(Title.MULTIPLAYER, "", seen = false) { 2 })
        assertTrue(warnsOfSplitScreen(Title.CAMPAIGN, "", seen = false) { 3 })
    }

    @Test
    fun aMapPacksLevelOneControllerOrDontShowAgainAreNot() {
        // A Special Ops level of Modern Warfare 3's packs (Dlc.levels): one player.
        assertFalse(warnsOfSplitScreen(Title.CAMPAIGN, "so_escape_hamburg", seen = false) { 2 })
        assertFalse(warnsOfSplitScreen(Title.MULTIPLAYER, "mp_crisis", seen = false) { 1 })
        assertFalse(warnsOfSplitScreen(Title.MULTIPLAYER, "mp_crisis", seen = true) { 2 })
    }

    @Test
    fun theControllersAreCountedOnlyWhenTheRestWouldWarn() {
        var counted = 0
        warnsOfSplitScreen(Title.MULTIPLAYER, "mp_crisis", seen = true) { counted++; 2 }
        warnsOfSplitScreen(Title.CAMPAIGN, "so_escape_hamburg", seen = false) { counted++; 2 }
        assertEquals(0, counted)
    }
}
