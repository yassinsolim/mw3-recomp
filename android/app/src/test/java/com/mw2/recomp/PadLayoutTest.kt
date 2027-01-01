package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Test

class PadLayoutTest {
    @Test
    fun bothOffReturnsStateUnchanged() {
        val input = PadPush(NativeBridge.LB or NativeBridge.B or NativeBridge.A, 120, 200)
        assertEquals(input, PadLayout.apply(input, flipTriggers = false, tactical = false))
    }

    @Test
    fun flippedSwapsBumpersAndTriggersCleanly() {
        // Holding LB + RB drives full LT + RT; released triggers leave LB/RB clear.
        val bumpersOnly = PadLayout.apply(
            PadPush(NativeBridge.LB or NativeBridge.RB or NativeBridge.X, 0, 0),
            flipTriggers = true,
            tactical = false,
        )
        assertEquals(NativeBridge.X, bumpersOnly.buttons)
        assertEquals(PadLayout.TRIGGER_FULL, bumpersOnly.leftTrigger)
        assertEquals(PadLayout.TRIGGER_FULL, bumpersOnly.rightTrigger)

        // Pulling LT/RT past threshold drives LB/RB; below threshold stays off.
        val triggersPulled = PadLayout.apply(
            PadPush(NativeBridge.A, PadLayout.TRIGGER_THRESHOLD, PadLayout.TRIGGER_THRESHOLD - 1),
            flipTriggers = true,
            tactical = false,
        )
        assertEquals(NativeBridge.A or NativeBridge.LB, triggersPulled.buttons)
        assertEquals(0, triggersPulled.leftTrigger)
        assertEquals(0, triggersPulled.rightTrigger)
    }

    @Test
    fun tacticalSwapsBAndR3WithoutTouchingOtherButtons() {
        val pressB = PadLayout.apply(
            PadPush(NativeBridge.B or NativeBridge.START, 10, 20),
            flipTriggers = false,
            tactical = true,
        )
        assertEquals(NativeBridge.R3 or NativeBridge.START, pressB.buttons)
        assertEquals(10, pressB.leftTrigger)
        assertEquals(20, pressB.rightTrigger)

        val pressR3 = PadLayout.apply(
            PadPush(NativeBridge.R3, 0, 0),
            flipTriggers = false,
            tactical = true,
        )
        assertEquals(NativeBridge.B, pressR3.buttons)
    }

    @Test
    fun tacticalFlippedComposesBothTransforms() {
        val input = PadPush(NativeBridge.RB or NativeBridge.R3, 255, 0)
        val out = PadLayout.apply(input, flipTriggers = true, tactical = true)
        assertEquals(NativeBridge.LB or NativeBridge.B, out.buttons)
        assertEquals(0, out.leftTrigger)
        assertEquals(PadLayout.TRIGGER_FULL, out.rightTrigger)
    }
}
