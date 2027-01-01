package com.mw2.recomp

import android.content.Context
import android.view.InputDevice
import android.view.MotionEvent
import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.hypot
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/**
 * The player's dead zone for a controller's sticks, from the arithmetic to
 * what a pad's events come to, and the two settings of a controller's look
 * (the dead zone and the share while aiming) in the preference file.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [34])
class StickDeadZoneTest {
    private val context: Context get() = RuntimeEnvironment.getApplication()

    @Before
    fun anEmptyFile() {
        SettingsFile.of(context).edit().clear().commit()
    }

    private fun scaled(x: Float, y: Float, percent: Int): Pair<Float, Float> {
        val scale = StickDeadZone.scale(x, y, percent)
        return x * scale to y * scale
    }

    private fun length(stick: Pair<Float, Float>) = hypot(stick.first, stick.second)

    // ---- the arithmetic ----

    @Test
    fun insideTheZoneAStickRestsWhicheverWayItLeans() {
        assertEquals(0f, StickDeadZone.scale(0.2f, 0f, 20), 0f)
        assertEquals(0f, StickDeadZone.scale(-0.13f, 0.13f, 20), 0f)
        assertEquals(0f, StickDeadZone.scale(0f, 0f, 0), 0f)
        // Each axis is inside 20%, the stick is not.
        assertTrue(StickDeadZone.scale(0.19f, 0.19f, 20) > 0f)
    }

    @Test
    fun pastTheZoneItStartsFromNothingAndEndsFull() {
        for (percent in listOf(0, 5, 20, 35)) {
            val dead = percent / 100f
            assertEquals(0.01f / (1f - dead), length(scaled(dead + 0.01f, 0f, percent)), 1e-4f)
            assertEquals(1f, length(scaled(0f, -1f, percent)), 1e-6f)
            var before = 0f
            for (at in 0..100) {
                val now = length(scaled(at / 100f, 0f, percent))
                assertTrue("falls at $at with $percent", now >= before)
                before = now
            }
        }
    }

    @Test
    fun theDirectionIsTheThumbs() {
        val (x, y) = scaled(0.1f, -0.7f, 25)
        assertEquals(atan2(-0.7f, 0.1f), atan2(y, x), 1e-5f)
    }

    @Test
    fun aCornerBeyondTheCircleIsAFullPushAndNoMore() {
        assertEquals(1f, length(scaled(1f, 1f, 10)), 1e-6f)
        assertEquals(1f, length(scaled(-0.9f, 0.9f, 0)), 1e-6f)
    }

    @Test
    fun aZoneOutOfRangeIsTheNearestThereIs() {
        assertEquals(StickDeadZone.scale(0.6f, 0f, 35), StickDeadZone.scale(0.6f, 0f, 90), 0f)
        assertEquals(StickDeadZone.scale(0.6f, 0f, 0), StickDeadZone.scale(0.6f, 0f, -20), 0f)
    }

    // ---- a pad's events ----

    private fun event(x: Float, y: Float): MotionEvent = MotionEvent.obtain(
        0L, 0L, MotionEvent.ACTION_MOVE, 1,
        arrayOf(MotionEvent.PointerProperties().apply { id = 0; toolType = MotionEvent.TOOL_TYPE_UNKNOWN }),
        arrayOf(MotionEvent.PointerCoords().apply {
            setAxisValue(MotionEvent.AXIS_X, x)
            setAxisValue(MotionEvent.AXIS_Y, y)
        }),
        0, 0, 1f, 1f, 9, 0, InputDevice.SOURCE_JOYSTICK, 0,
    )

    private fun reading(x: Float, y: Float, deadZone: Int = StickDeadZone.AUTOMATIC): PadReading =
        event(x, y).let { PadReadings.of(it, PadAxes.of(it), deadZone) }.single()

    @Test
    fun aPlayerWhoChoseNothingHasEachAxisWithoutEightPercentAsBefore() {
        val pushed = reading(0.5f, -0.07f)
        assertEquals((0.5f - 0.08f) / 0.92f, pushed.lx, 1e-6f)
        assertEquals(0f, pushed.ly, 0f)
    }

    @Test
    fun aWornStickDriftsUntilTheZoneIsPastIt() {
        assertTrue(abs(reading(0.15f, 0.05f).lx) > 0f)
        assertFalse(reading(0.15f, 0.05f).atRest)
        val still = reading(0.15f, 0.05f, deadZone = 20)
        assertEquals(0f, still.lx, 0f)
        assertEquals(0f, still.ly, 0f)
        assertTrue(still.atRest)
    }

    @Test
    fun withAZoneOfNothingASmallPushIsThereButAPadOnTheTableIsNotBeingPlayedWith() {
        val resting = reading(0.03f, 0f, deadZone = 0)
        assertEquals(0.03f, resting.lx, 1e-6f)
        assertTrue(resting.atRest)
        assertFalse(reading(0.2f, 0f, deadZone = 0).atRest)
    }

    // ---- the settings ----

    @Test
    fun anOlderVersionsFileKeepsThePadAsItWas() {
        SettingsFile.of(context).edit().putBoolean("gamepad", true).putFloat("touchLookAiming", 0.6f).commit()
        val prefs = Prefs(context)
        assertEquals(StickDeadZone.AUTOMATIC, prefs.padDeadZone)
        assertEquals(1f, prefs.padAiming, 0f)
        assertEquals(0.6f, prefs.touchLookAiming, 0f)
    }

    @Test
    fun aChoiceIsKeptAndTheFingersShareIsItsOwn() {
        val prefs = Prefs(context)
        prefs.padDeadZone = 0
        prefs.padAiming = 0.7f
        assertEquals(0, Prefs(context).padDeadZone)
        assertEquals(0.7f, Prefs(context).padAiming, 0f)
        assertEquals(1f, Prefs(context).touchLookAiming, 0f)
        prefs.padDeadZone = StickDeadZone.AUTOMATIC
        assertEquals(StickDeadZone.AUTOMATIC, Prefs(context).padDeadZone)
    }

    @Test
    fun aValueOutOfRangeIsBroughtInHoweverItGotThere() {
        val prefs = Prefs(context)
        prefs.padDeadZone = 80
        prefs.padAiming = 9f
        assertEquals(35, prefs.padDeadZone)
        assertEquals(1.5f, prefs.padAiming, 0f)
        SettingsFile.of(context).edit().putInt("padDeadZone", -40).putFloat("padAiming", 0f).commit()
        assertEquals(StickDeadZone.AUTOMATIC, Prefs(context).padDeadZone)
        assertEquals(0.25f, Prefs(context).padAiming, 0f)
    }
}
