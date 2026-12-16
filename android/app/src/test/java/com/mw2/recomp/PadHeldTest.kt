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
        buttons = NativeBridge.A or NativeBridge.LB or NativeBridge.UP or NativeBridge.RIGHT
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
        assertEquals(NativeBridge.UP or NativeBridge.RIGHT, pad.buttons)
        assertArrayEquals(floatArrayOf(0.5f, -0.75f, 1f, -0.25f), pad.axes, 0f)
        assertEquals((0.5f * PadTriggers.FULL).toInt(), pad.triggers.value(PadTriggers.LEFT))
        assertEquals(PadTriggers.FULL, pad.triggers.value(PadTriggers.RIGHT))
    }

    @Test
    fun aDpadHeldThroughASwapChangeIsKeptAsAHatIsAnAxisAndAndroidSaysNothingMoreOfItUntilItChanges() {
        val pad = heldEverything()
        pad.releaseButtons()
        // Every face button and shoulder is let go; the four directions are not.
        for (bit in listOf(NativeBridge.A, NativeBridge.B, NativeBridge.X, NativeBridge.Y, NativeBridge.LB, NativeBridge.RB)) {
            assertEquals("bit $bit", 0, pad.buttons and bit)
        }
        assertEquals(NativeBridge.UP or NativeBridge.RIGHT, pad.buttons and PadReplay.DPAD)
        // The next report of the pad repeats the hat and the bits stay as they were.
        val repeats = PadReplay.pushes(
            listOf(PadReading(0f, 0f, 0f, 0f, 0f, 0f, 1f, -1f)), pad.triggers, pad.buttons,
        )
        assertEquals(NativeBridge.UP or NativeBridge.RIGHT, repeats.last().buttons)
    }

    @Test
    fun aStickHeldThroughTheMenuIsLetGoAsItOpensBecauseTheMenuTakesItsEventsAndNothingSaysWhereItIsAtClose() {
        // The game is not paused by the menu, so a stick left as it was would walk the player on under it; and
        // while the menu is up the pad's motion goes to the menu and not to GamepadInput, so a value kept
        // through it would be a guess at close, held by a thumb that may have come off meanwhile. Zero is the
        // safe one: the next report of the stick sets it, and a stick that is moved at all is reported.
        val game = File(sources, "GameActivity.kt").readText()
        val motion = game.substringAfter("override fun onGenericMotionEvent(event: MotionEvent): Boolean {")
            .substringBefore("\n    }")
        assertTrue(motion.contains("if (menu.isOpen) return menu.onMotion(event)"))
        assertTrue(motion.indexOf("menu.isOpen") < motion.indexOf("pads.onMotion(event)"))
        val pad = heldEverything()
        pad.releaseAll()
        assertArrayEquals(floatArrayOf(0f, 0f, 0f, 0f), pad.axes, 0f)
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
