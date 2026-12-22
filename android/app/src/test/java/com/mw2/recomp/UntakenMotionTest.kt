package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * A stick or hat motion the game did not take: it stops at the game's screen
 * in the game and nowhere else, only a pad's is stopped, and the log says
 * why once for each device.
 */
class UntakenMotionTest {

    private val joystick = PadSlots.SOURCE_JOYSTICK
    private val gamepad = PadSlots.SOURCE_GAMEPAD
    private val both = joystick or gamepad
    private val mouse = 0x2002
    private val touchpad = 0x100008
    private val move = 2
    private val hoverMove = 7

    private fun dropped(
        started: Boolean = true, editing: Boolean = false, menuOpen: Boolean = false, helpOpen: Boolean = false,
        source: Int = joystick,
    ) = UntakenMotion.dropped(started, editing, menuOpen, helpOpen, source)

    @Test
    fun inTheGameAPadsMotionStopsAtTheScreen() {
        assertTrue(dropped(source = joystick))
        assertTrue(dropped(source = gamepad))
        assertTrue(dropped(source = both))
        // A pad that is also a keyboard to Android (the gamepad source comes with the keyboard's).
        assertTrue(dropped(source = both or 0x101))
    }

    @Test
    fun whereAPadDrivesTheScreenTheMotionGoesOnToAndroid() {
        assertFalse(dropped(started = false))
        assertFalse(dropped(editing = true))
        assertFalse(dropped(menuOpen = true))
        assertFalse(dropped(helpOpen = true))
    }

    @Test
    fun aMousesOrATouchpadsMotionGoesOnToAndroid() {
        assertFalse(dropped(source = mouse))
        assertFalse(dropped(source = touchpad))
        assertFalse(dropped(source = 0x101))
        assertFalse(dropped(source = 0))
    }

    @Test
    fun whyAMotionIsTurnedDownBeforeItsDeviceIsLookedAt() {
        // The switch comes first: with it off nothing else is read.
        assertEquals(UntakenMotion.Why.PADS_OFF, UntakenMotion.why(padsOn = false, source = joystick, action = move))
        assertEquals(UntakenMotion.Why.PADS_OFF, UntakenMotion.why(padsOn = false, source = mouse, action = hoverMove))
        assertEquals(UntakenMotion.Why.NO_JOYSTICK_SOURCE, UntakenMotion.why(padsOn = true, source = gamepad, action = move))
        assertEquals(UntakenMotion.Why.NO_JOYSTICK_SOURCE, UntakenMotion.why(padsOn = true, source = mouse, action = move))
        assertEquals(UntakenMotion.Why.NOT_A_MOVE, UntakenMotion.why(padsOn = true, source = joystick, action = hoverMove))
        assertNull(UntakenMotion.why(padsOn = true, source = joystick, action = move))
        assertNull(UntakenMotion.why(padsOn = true, source = both, action = move))
    }

    @Test
    fun theLogSaysItOnceForADeviceAndAgainWhenTheReasonChanges() {
        val told = UntakenMotion.Told()
        assertTrue(told.firstTime(7, UntakenMotion.Why.PADS_OFF))
        repeat(500) { assertFalse(told.firstTime(7, UntakenMotion.Why.PADS_OFF)) }
        // Another device has its own line.
        assertTrue(told.firstTime(9, UntakenMotion.Why.PADS_OFF))
        assertFalse(told.firstTime(7, UntakenMotion.Why.PADS_OFF))
        // The switch was turned on and the device is not a controller: another reason, another line.
        assertTrue(told.firstTime(7, UntakenMotion.Why.NO_SLOT))
        assertFalse(told.firstTime(7, UntakenMotion.Why.NO_SLOT))
        assertFalse(told.firstTime(9, UntakenMotion.Why.PADS_OFF))
    }

    @Test
    fun aDeviceThatWentIsToldOfAgainUnderItsId() {
        val told = UntakenMotion.Told()
        assertTrue(told.firstTime(7, UntakenMotion.Why.NO_SLOT))
        told.forget(7)
        assertTrue(told.firstTime(7, UntakenMotion.Why.NO_SLOT))
        // Forgetting a device nothing was said of is nothing.
        told.forget(40)
        assertTrue(told.firstTime(40, UntakenMotion.Why.NOT_A_MOVE))
    }

    @Test
    fun theLogLineNamesTheDeviceTheReasonAndWhatBecomesOfTheMotion() {
        assertEquals(
            "pad: a stick or hat motion from \"Retroid Pocket Controller\" id 4 (source 0x1000411) is not the game's: " +
                "Physical controllers is off. With no menu, help page or editor open it stops here; " +
                "Android gets no D-pad keys of it to move the focus with",
            UntakenMotion.logLine("Retroid Pocket Controller", 4, both, UntakenMotion.Why.PADS_OFF),
        )
        assertEquals(
            "pad: a stick or hat motion from \"hat only\" id 12 (source 0x1000010) is not the game's: " +
                "its device gets no slot (no A button and no stick). " +
                "With no menu, help page or editor open it stops here; Android gets no D-pad keys of it to move the focus with",
            UntakenMotion.logLine("hat only", 12, joystick, UntakenMotion.Why.NO_SLOT, "no A button and no stick"),
        )
        // An event that names no device.
        assertTrue(UntakenMotion.logLine(null, -1, joystick, UntakenMotion.Why.NOT_A_MOVE).startsWith("pad: a stick or hat motion from \"?\" id -1 "))
    }
}
