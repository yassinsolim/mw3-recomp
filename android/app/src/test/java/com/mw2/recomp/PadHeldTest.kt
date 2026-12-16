package com.mw2.recomp

import java.io.File
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * What a pad holds when the app lets go (PadHeld): after the swap of A with
 * B and X with Y changed, a stick held through the change keeps its value
 * (Android sends nothing more of a stick until it moves, so a zero written
 * over it stays a zero), and a pad that is gone or whose events are the
 * menu's leaves nothing held.
 */
class PadHeldTest {

    private val sources = File("src/main/java/com/mw2/recomp")

    private fun heldEverything(): PadHeld = PadHeld().apply {
        buttons = NativeBridge.A or NativeBridge.LB or NativeBridge.UP
        axes[0] = 0.5f
        axes[1] = -0.75f
        axes[2] = 1f
        axes[3] = -0.25f
        triggers.axis(PadTriggers.LEFT, 0.5f)
        triggers.key(PadTriggers.RIGHT, true)
    }

    @Test
    fun theButtonsOfASwapChangeAreLetGoAndAStickHeldThroughItKeepsItsValue() {
        val pad = heldEverything()
        pad.releaseButtons()
        assertEquals(0, pad.buttons)
        assertArrayEquals(floatArrayOf(0.5f, -0.75f, 1f, -0.25f), pad.axes, 0f)
        assertEquals((0.5f * PadTriggers.FULL).toInt(), pad.triggers.value(PadTriggers.LEFT))
        assertEquals(PadTriggers.FULL, pad.triggers.value(PadTriggers.RIGHT))
    }

    @Test
    fun aPadThatIsGoneOrHandedToTheMenuHasNothingHeld() {
        val pad = heldEverything()
        pad.releaseAll()
        assertEquals(0, pad.buttons)
        assertArrayEquals(floatArrayOf(0f, 0f, 0f, 0f), pad.axes, 0f)
        assertEquals(0, pad.triggers.value(PadTriggers.LEFT))
        assertEquals(0, pad.triggers.value(PadTriggers.RIGHT))
    }

    @Test
    fun theGamepadInputKeepsOnePadHeldForEachPlayerAndLetsGoInTwoWays() {
        val input = File(sources, "GamepadInput.kt").readText()
        assertTrue(input.contains("private val held = Array(4) { PadHeld() }"))
        // The menu and the switch-off let go of everything.
        val all = input.substringAfter("fun release() {").substringBefore("\n    }")
        assertTrue(all.contains("held[slot].releaseAll()"))
        // The swap's change lets go of the buttons only.
        val buttons = input.substringAfter("fun releaseButtons() {").substringBefore("\n    }")
        assertTrue(buttons.contains("held[slot].releaseButtons()"))
        assertFalse(buttons.contains("releaseAll"))
        assertFalse(buttons.contains("axes"))
        // A pad that is gone has nothing held.
        assertTrue(
            input.substringAfter("private fun gone(gone: PadSlots.Gone) {").substringBefore("\n    }")
                .contains("held[slot].releaseAll()"),
        )
        // The menu over the game takes the pads' events: everything is let go as it opens.
        val game = File(sources, "GameActivity.kt").readText()
        assertTrue(
            game.substringAfter("private fun showMenu() {").substringBefore("overlay.releaseEverything()")
                .contains("pads.release()"),
        )
    }
}
