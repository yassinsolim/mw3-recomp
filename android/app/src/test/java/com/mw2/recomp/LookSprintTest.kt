package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * "Double-tap the look area to sprint": which second touch presses sprint,
 * for how long, and which touches press nothing.
 */
class LookSprintTest {

    /** 100 dp on the AYN Thor's screen. */
    private val reach = 230f

    /** A tap that came up at [upAt]. */
    private fun tapped(upAt: Long, x: Float = 900f, y: Float = 500f) = LookSprint().apply { up(x, y, upAt, tap = true) }

    @Test
    fun theSecondTapPressesSprint() {
        val sprint = tapped(1000)
        assertFalse(sprint.pressed(1000))
        assertTrue(sprint.down(905f, 498f, 1150, reach))
        assertTrue(sprint.pressed(1150))
    }

    @Test
    fun oneTouchPressesNothing() {
        val sprint = LookSprint()
        assertFalse(sprint.down(900f, 500f, 1000, reach))
        assertFalse(sprint.pressed(1000))
        assertEquals(LookSprint.NOT_YET, sprint.nextChangeAt(1000))
    }

    @Test
    fun theSecondTouchMustComeInTime() {
        assertTrue(tapped(1000).down(900f, 500f, 1000 + LookSprint.DOUBLE_TAP_MILLIS, reach))
        assertFalse(tapped(1000).down(900f, 500f, 1001 + LookSprint.DOUBLE_TAP_MILLIS, reach))
        // A touch reported from before the tap came up is no second tap.
        assertFalse(tapped(1000).down(900f, 500f, 999, reach))
    }

    @Test
    fun theSecondTouchMustBeNear() {
        assertTrue(tapped(1000).down(900f + reach, 500f, 1100, reach))
        assertFalse(tapped(1000).down(901f + reach, 500f, 1100, reach))
        // The distance is the straight one, not each axis by itself.
        assertFalse(tapped(1000).down(900f + reach * 0.8f, 500f + reach * 0.8f, 1100, reach))
    }

    @Test
    fun aHeldOrMovedTouchArmsNothing() {
        // The view says it was no tap (TouchLook.isTap): a thumb that rested or turned the view.
        val sprint = LookSprint()
        sprint.up(900f, 500f, 1000, tap = false)
        assertFalse(sprint.down(900f, 500f, 1100, reach))
        // And it forgets the tap before it.
        val other = tapped(1000)
        other.up(900f, 500f, 1050, tap = false)
        assertFalse(other.down(900f, 500f, 1100, reach))
    }

    @Test
    fun theClickLastsItsTimeAndIsLetGo() {
        val sprint = tapped(1000)
        sprint.down(900f, 500f, 1100, reach)
        assertEquals(1100 + LookSprint.PRESS_MILLIS, sprint.nextChangeAt(1100))
        assertTrue(sprint.pressed(1099 + LookSprint.PRESS_MILLIS))
        assertFalse(sprint.pressed(1100 + LookSprint.PRESS_MILLIS))
        assertEquals(LookSprint.NOT_YET, sprint.nextChangeAt(1100 + LookSprint.PRESS_MILLIS))
    }

    @Test
    fun aThirdTouchStartsOver() {
        val sprint = tapped(1000)
        assertTrue(sprint.down(900f, 500f, 1100, reach))
        // The second tap is not the first of another pair: the view does not report its coming up.
        assertFalse(sprint.down(900f, 500f, 1250, reach))
        // A touch that was not a second tap uses the tap up too.
        val other = tapped(1000)
        assertFalse(other.down(100f, 100f, 1100, reach))
        assertFalse(other.down(900f, 500f, 1150, reach))
    }

    @Test
    fun cancelLetsGoAndForgets() {
        val sprint = tapped(1000)
        sprint.down(900f, 500f, 1100, reach)
        sprint.cancel()
        assertFalse(sprint.pressed(1110))
        assertEquals(LookSprint.NOT_YET, sprint.nextChangeAt(1110))
        val armed = tapped(1000)
        armed.cancel()
        assertFalse(armed.down(900f, 500f, 1100, reach))
    }

    @Test
    fun itWaitsWithTheOthers() {
        // The view takes the least of its helpers' times and compares it with AimWhenFiring's "not yet".
        assertEquals(AimWhenFiring.NOT_YET, LookSprint.NOT_YET)
    }

    @Test
    fun theViewAsksOnlyWhenTheSettingIsOn() {
        // Off, a touch of the look area is what it was: LookSprint is not told of it and the press is not claimed.
        val view = java.io.File("src/main/java/com/mw2/recomp/TouchOverlayView.kt").readText()
        assertTrue(view.contains("look.sprinted = prefs.lookSprint && lookSprint.down("))
        assertTrue(view.contains("if (prefs.lookSprint) lookSprint.up("))
    }

    @Test
    fun theTimeAllowedIsThreeTenthsOfASecond() {
        // In numbers, so that a longer time, which takes more of the look's second touches, shows here.
        assertTrue(tapped(upAt = 1000).down(900f, 500f, 1300, reach))
        assertFalse(tapped(upAt = 1000).down(900f, 500f, 1301, reach))
    }

    @Test
    fun itIsOffUntilThePlayerTurnsItOn() {
        val prefs = java.io.File("src/main/java/com/mw2/recomp/Prefs.kt").readText()
        assertTrue(prefs.contains("store.getBoolean(KEY_LOOK_SPRINT, false)"))
    }

    @Test
    fun theViewSendsTheClickAndTheTouchThatSprintedIsNoTap() {
        val view = java.io.File("src/main/java/com/mw2/recomp/TouchOverlayView.kt").readText()
        // The click reaches the game as the left stick's button ...
        assertTrue(view.contains("if (lookSprint.pressed(now)) buttons = buttons or NativeBridge.L3"))
        // ... and the touch that pressed it is not looked at again as a tap: it neither fires nor arms the next.
        assertTrue(view.contains("} else if (look != null && !look.sprinted) {"))
    }
}
