package com.mw2.recomp

import android.view.InputDevice
import android.view.MotionEvent
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/**
 * Which axes of a pad are its triggers and its right stick. Android names them by the key layout of the pad's
 * model: an Xbox, a PlayStation pad and the Odin's (LTRIGGER and RTRIGGER, or BRAKE and GAS) have the right stick
 * on Z and RZ. A pad Android has no layout for gets the generic one, Z, RZ, RX and RY and no named trigger, and
 * two kinds of pad share that: an Xbox 360 compatible pad has its triggers on Z and RZ and its right stick on RX
 * and RY, a PlayStation-style HID pad its right stick on Z and RZ and its triggers on RX and RY. Such a pad is read
 * as it always was until its axes have shown which pair rests at the bottom of its range (TriggerLearner).
 *
 * The events carry what Android hands over: every report says all the axes, and those that have not moved since
 * the pad was connected say 0, whatever they rest at.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [34])
class PadAxesTest {
    private val sticks = intArrayOf(MotionEvent.AXIS_X, MotionEvent.AXIS_Y, MotionEvent.AXIS_HAT_X, MotionEvent.AXIS_HAT_Y)

    /** The range Android gives an axis: 0 to 1 for a named trigger, -1 to 1 for the rest. */
    private fun rangeOf(axis: Int) = when (axis) {
        MotionEvent.AXIS_LTRIGGER, MotionEvent.AXIS_RTRIGGER, MotionEvent.AXIS_BRAKE, MotionEvent.AXIS_GAS -> AxisRange(0f, 1f)
        else -> AxisRange(-1f, 1f)
    }

    private fun padWith(vararg axes: Int) = PadAxes.of { if (it in axes) rangeOf(it) else null }

    private fun assertRightStick(pad: PadAxes, rightX: Int, rightY: Int) {
        assertEquals(rightX, pad.rightX)
        assertEquals(rightY, pad.rightY)
    }

    // Z and RZ for the right stick, as before, wherever the pad names its triggers or lacks an axis.

    @Test
    fun anXboxOrPlayStationPadHasItsRightStickOnZAndRZ() {
        val pad = padWith(*sticks, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ, MotionEvent.AXIS_LTRIGGER, MotionEvent.AXIS_RTRIGGER)
        assertRightStick(pad, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ)
        assertNull(pad.triggersOn)
    }

    @Test
    fun theOdinsPadHasItsRightStickOnZAndRZAndItsTriggersOnBrakeAndGas() {
        // dumpsys input on the AYN Thor: X, Y, Z, RZ, GAS, BRAKE and the hat.
        val pad = padWith(*sticks, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ, MotionEvent.AXIS_GAS, MotionEvent.AXIS_BRAKE)
        assertRightStick(pad, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ)
        assertNull(pad.triggersOn)
    }

    @Test
    fun aPadWithOnlyOneNamedTriggerStillHasItsRightStickOnZAndRZ() {
        val pad = padWith(*sticks, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ, MotionEvent.AXIS_RX, MotionEvent.AXIS_GAS)
        assertRightStick(pad, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ)
        assertNull(pad.triggersOn)
    }

    @Test
    fun aPadWithTheRightStickOnZAndRZAndNoAxisForTheTriggersIsAsItWas() {
        // The triggers of such a pad are keys (PadTriggers): nothing here to read for them.
        assertRightStick(padWith(*sticks, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ), MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ)
    }

    @Test
    fun aPadWithOnlyRXAndRYHasItsRightStickThere() {
        val pad = padWith(*sticks, MotionEvent.AXIS_RX, MotionEvent.AXIS_RY, MotionEvent.AXIS_GAS, MotionEvent.AXIS_BRAKE)
        assertRightStick(pad, MotionEvent.AXIS_RX, MotionEvent.AXIS_RY)
    }

    @Test
    fun aDeviceThatIsNotKnownHasTheUsualAxes() {
        assertRightStick(padWith(), MotionEvent.AXIS_RX, MotionEvent.AXIS_RY)
    }

    @Test
    fun aPadWithZRZRXAndRYAndNoNamedTriggerIsReadAsItAlwaysWasUntilItHasShownWhichAreItsTriggers() {
        val pad = padWith(*sticks, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ, MotionEvent.AXIS_RX, MotionEvent.AXIS_RY)
        assertRightStick(pad, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ)
        assertNull(pad.triggersOn)
    }

    // What the events of such pads come to.

    private fun report(vararg axes: Pair<Int, Float>) = MotionEvent.PointerCoords().apply {
        for ((axis, value) in axes) setAxisValue(axis, value)
    }

    private fun batched(vararg reports: MotionEvent.PointerCoords): MotionEvent {
        val properties = MotionEvent.PointerProperties().apply {
            id = 0
            toolType = MotionEvent.TOOL_TYPE_UNKNOWN
        }
        val event = MotionEvent.obtain(
            0L, 0L, MotionEvent.ACTION_MOVE, 1, arrayOf(properties), arrayOf(reports[0]),
            0, 0, 1f, 1f, 9, 0, InputDevice.SOURCE_JOYSTICK, 0,
        )
        for (at in 1 until reports.size) event.addBatch(at.toLong(), arrayOf(reports[at]), 0)
        return event
    }

    /** One pad as Android hands it over: every report says all the axes, those that never moved still 0. */
    private inner class Pad(val axes: PadAxes) {
        private val held = HashMap<Int, Float>()
        private val triggers = PadTriggers()

        private fun coords(moves: Array<out Pair<Int, Float>>): MotionEvent.PointerCoords {
            for ((axis, value) in moves) held[axis] = value
            return this@PadAxesTest.report(*held.map { it.key to it.value }.toTypedArray())
        }

        /** The reading of one report that moves the axes given. */
        fun report(vararg moves: Pair<Int, Float>): PadReading = PadReadings.of(batched(coords(moves)), axes).single()

        /** The same reports, in one event, as the runtime is told them. */
        fun tell(vararg reports: Array<Pair<Int, Float>>): List<PadPush> =
            PadReplay.pushes(PadReadings.of(batched(*reports.map { coords(it) }.toTypedArray()), axes), triggers, 0)

        /** The readings of the same reports in one event. */
        fun readings(vararg reports: Array<Pair<Int, Float>>): List<PadReading> =
            PadReadings.of(batched(*reports.map { coords(it) }.toTypedArray()), axes)
    }

    private fun dead(raw: Float) = (raw - 0.08f) / 0.92f

    @Test
    fun aPadThatHasNotReportedItsTriggersFiresNothingOnEitherLayout() {
        // Android's first answer for a trigger that rests at -1 is 0, which is half pulled in a range of -1 to 1.
        val pad = Pad(padWith(*sticks, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ, MotionEvent.AXIS_RX, MotionEvent.AXIS_RY))
        repeat(5) {
            val reading = pad.report(
                MotionEvent.AXIS_Z to 0f, MotionEvent.AXIS_RZ to 0f, MotionEvent.AXIS_RX to 0f, MotionEvent.AXIS_RY to 0f,
            )
            assertTrue(reading.atRest)
            assertEquals(0f, reading.lt, 0f)
            assertEquals(0f, reading.rt, 0f)
        }
        assertEquals(listOf(PadPush(0, 0, 0)), pad.tell(arrayOf(MotionEvent.AXIS_Z to 0f)))
        assertNull(pad.axes.triggersOn)
    }

    @Test
    fun aPadWithTheXpadLayoutHasItsTriggersReadOnceItHasShownThemAtRest() {
        val pad = Pad(padWith(*sticks, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ, MotionEvent.AXIS_RX, MotionEvent.AXIS_RY))
        // Until then it is read as it always was: a pulled trigger is the right stick pushed.
        pad.report(MotionEvent.AXIS_RZ to -0.98f)
        val before = pad.report(MotionEvent.AXIS_RZ to 1f)
        assertEquals(1f, before.ry, 1e-6f)
        assertEquals(0f, before.rt, 0f)
        // Both triggers pulled and let go, then two more reports (a stick that moves).
        pad.report(MotionEvent.AXIS_RZ to -1f)
        pad.report(MotionEvent.AXIS_Z to -0.97f)
        pad.report(MotionEvent.AXIS_Z to 1f)
        pad.report(MotionEvent.AXIS_Z to -1f)
        pad.report(MotionEvent.AXIS_RX to 0.01f)
        pad.report(MotionEvent.AXIS_RX to 0.02f)
        assertEquals(AxisPair.ZRZ, pad.axes.triggersOn)
        assertRightStick(pad.axes, MotionEvent.AXIS_RX, MotionEvent.AXIS_RY)
        // From then on a pull is a pull, and the right stick is RX and RY.
        val pulled = pad.report(MotionEvent.AXIS_RZ to 1f)
        assertEquals(1f, pulled.rt, 1e-6f)
        assertEquals(0f, pulled.lt, 0f)
        assertEquals(0f, pulled.ry, 0f)
        val turned = pad.report(MotionEvent.AXIS_RZ to -1f, MotionEvent.AXIS_RX to 0.9f, MotionEvent.AXIS_RY to -0.5f)
        assertEquals(dead(0.9f), turned.rx, 1e-6f)
        assertEquals(-dead(0.5f), turned.ry, 1e-6f)
        assertEquals(0f, turned.lt, 0f)
        assertEquals(0f, turned.rt, 0f)
    }

    @Test
    fun aTapOfAnXpadStylePadsTriggerInsideOneFrameStillReachesTheRuntime() {
        val pad = Pad(padWith(*sticks, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ, MotionEvent.AXIS_RX, MotionEvent.AXIS_RY))
        pad.report(MotionEvent.AXIS_Z to -1f, MotionEvent.AXIS_RZ to -1f)
        pad.report(MotionEvent.AXIS_RX to 0.01f)
        pad.report(MotionEvent.AXIS_RX to 0.02f)
        assertEquals(AxisPair.ZRZ, pad.axes.triggersOn)
        assertEquals(
            listOf(PadPush(0, 0, 255), PadPush(0, 0, 0)),
            pad.tell(arrayOf(MotionEvent.AXIS_RZ to 1f), arrayOf(MotionEvent.AXIS_RZ to -1f)),
        )
    }

    @Test
    fun aPlayStationStylePadKeepsItsRightStickOnZAndRZAndGetsItsTriggersOnRXAndRY() {
        val pad = Pad(padWith(*sticks, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ, MotionEvent.AXIS_RX, MotionEvent.AXIS_RY))
        // The right stick reports from the start, near the middle, and turns the view.
        assertTrue(pad.report(MotionEvent.AXIS_Z to 0.004f, MotionEvent.AXIS_RZ to 0.004f).atRest)
        val turned = pad.report(MotionEvent.AXIS_Z to 0.5f, MotionEvent.AXIS_RZ to -0.5f)
        assertEquals(dead(0.5f), turned.rx, 1e-6f)
        assertEquals(-dead(0.5f), turned.ry, 1e-6f)
        assertEquals(0f, turned.lt, 0f)
        assertEquals(0f, turned.rt, 0f)
        // Pushed to its limits it is still a stick, and fires nothing.
        repeat(20) { pad.report(MotionEvent.AXIS_Z to -1f, MotionEvent.AXIS_RZ to 0.1f) }
        repeat(20) { pad.report(MotionEvent.AXIS_Z to 0.05f, MotionEvent.AXIS_RZ to -1f) }
        repeat(20) {
            val reading = pad.report(MotionEvent.AXIS_Z to 0.004f, MotionEvent.AXIS_RZ to 0.004f)
            assertEquals(0f, reading.lt, 0f)
            assertEquals(0f, reading.rt, 0f)
        }
        assertNull(pad.axes.triggersOn)
        // L2 and R2 pulled and let go; the stick moves a little.
        pad.report(MotionEvent.AXIS_RX to -0.99f)
        pad.report(MotionEvent.AXIS_RX to 0.8f)
        pad.report(MotionEvent.AXIS_RX to -1f)
        pad.report(MotionEvent.AXIS_RY to -0.99f)
        pad.report(MotionEvent.AXIS_RY to 1f)
        pad.report(MotionEvent.AXIS_RY to -1f)
        pad.report(MotionEvent.AXIS_Z to 0.01f)
        pad.report(MotionEvent.AXIS_Z to 0.02f)
        assertEquals(AxisPair.RXRY, pad.axes.triggersOn)
        // The right stick is where it was, and R2 is the right trigger.
        assertRightStick(pad.axes, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ)
        val pulled = pad.report(MotionEvent.AXIS_RY to 1f)
        assertEquals(1f, pulled.rt, 1e-6f)
        assertEquals(0f, pulled.rx, 0f)
        assertEquals(0f, pulled.ry, 0f)
        val both = pad.report(MotionEvent.AXIS_RX to 1f, MotionEvent.AXIS_Z to 0.5f)
        assertEquals(1f, both.lt, 1e-6f)
        assertEquals(1f, both.rt, 1e-6f)
        assertEquals(dead(0.5f), both.rx, 1e-6f)
    }

    @Test
    fun theReportsOfOneEventAreLearntFromInTheOrderTheyCameAndEachIsReadAsLearntByThen() {
        val pad = Pad(padWith(*sticks, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ, MotionEvent.AXIS_RX, MotionEvent.AXIS_RY))
        // The right stick moves within its middle (a stick at rest) while the triggers rest at the bottom.
        val readings = pad.readings(
            arrayOf(MotionEvent.AXIS_Z to -1f, MotionEvent.AXIS_RZ to -1f, MotionEvent.AXIS_RX to 0.1f),
            arrayOf(MotionEvent.AXIS_RX to 0.12f),
            arrayOf(MotionEvent.AXIS_RX to 0.15f),
            arrayOf(MotionEvent.AXIS_RX to 0.18f),
        )
        // The first two reports are read as the pad always was: its right stick in a corner.
        assertEquals(-1f, readings[0].rx, 1e-6f)
        assertEquals(-1f, readings[0].ry, 1e-6f)
        assertEquals(-1f, readings[1].rx, 1e-6f)
        // The third has shown them to be triggers at rest.
        assertEquals(dead(0.15f), readings[2].rx, 1e-6f)
        assertEquals(0f, readings[2].ry, 0f)
        assertEquals(0f, readings[2].lt, 0f)
        assertEquals(0f, readings[2].rt, 0f)
        assertEquals(dead(0.18f), readings[3].rx, 1e-6f)
        assertEquals(AxisPair.ZRZ, pad.axes.triggersOn)
    }

    @Test
    fun anXpadStylePadsTriggersHeldHalfDownStayItsTriggersAndLetGoDoNotTurnTheView() {
        val pad = Pad(padWith(*sticks, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ, MotionEvent.AXIS_RX, MotionEvent.AXIS_RY))
        pad.report(MotionEvent.AXIS_Z to -1f, MotionEvent.AXIS_RZ to -1f)
        pad.report(MotionEvent.AXIS_RX to 0.01f)
        pad.report(MotionEvent.AXIS_RX to 0.02f)
        assertEquals(AxisPair.ZRZ, pad.axes.triggersOn)
        // Aim and fire at half pressure for a while: half pulled triggers, the view still.
        repeat(50) {
            val held = pad.report(MotionEvent.AXIS_Z to 0.01f, MotionEvent.AXIS_RZ to 0.01f)
            assertEquals(0.505f, held.lt, 1e-6f)
            assertEquals(0.505f, held.rt, 1e-6f)
            assertEquals(0f, held.rx, 0f)
            assertEquals(0f, held.ry, 0f)
        }
        // Let go: no trigger, and the right stick at rest turns nothing.
        val after = pad.report(MotionEvent.AXIS_Z to -1f, MotionEvent.AXIS_RZ to -1f)
        assertEquals(AxisPair.ZRZ, pad.axes.triggersOn)
        assertEquals(0f, after.lt, 0f)
        assertEquals(0f, after.rt, 0f)
        assertEquals(0f, after.rx, 0f)
        assertEquals(0f, after.ry, 0f)
    }

    @Test
    fun aPadWhoseTriggersRangeFromZeroToOneRestAtItsBottomWithoutHavingToMove() {
        val pad = Pad(PadAxes.of { axis ->
            when (axis) {
                MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ -> AxisRange(0f, 1f)
                in sticks.toList() + listOf(MotionEvent.AXIS_RX, MotionEvent.AXIS_RY) -> AxisRange(-1f, 1f)
                else -> null
            }
        })
        repeat(3) { pad.report(MotionEvent.AXIS_RX to 0.01f * it) }
        assertEquals(AxisPair.ZRZ, pad.axes.triggersOn)
        assertEquals(0.5f, pad.report(MotionEvent.AXIS_Z to 0.5f).lt, 1e-6f)
    }

    @Test
    fun aPadWithNamedTriggersIsReadAsItWasAndLearnsNothing() {
        val pad = Pad(padWith(*sticks, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ, MotionEvent.AXIS_LTRIGGER, MotionEvent.AXIS_RTRIGGER))
        val reading = pad.report(
            MotionEvent.AXIS_Z to 1f, MotionEvent.AXIS_RZ to -1f, MotionEvent.AXIS_LTRIGGER to 0.5f, MotionEvent.AXIS_RTRIGGER to 1f,
        )
        assertEquals(1f, reading.rx, 1e-6f)
        assertEquals(-1f, reading.ry, 1e-6f)
        assertEquals(0.5f, reading.lt, 1e-6f)
        assertEquals(1f, reading.rt, 1e-6f)
        // Z and RZ at the bottom of their ranges for as long as you like: the right stick held in a corner.
        repeat(30) { pad.report(MotionEvent.AXIS_Z to -1f, MotionEvent.AXIS_RZ to -1f, MotionEvent.AXIS_LTRIGGER to 0f, MotionEvent.AXIS_RTRIGGER to 0f) }
        assertNull(pad.axes.triggersOn)
        val corner = pad.report(MotionEvent.AXIS_RX to 0.3f)
        assertEquals(-1f, corner.rx, 1e-6f)
        assertEquals(-1f, corner.ry, 1e-6f)
        assertEquals(0f, corner.lt, 0f)
        assertEquals(0f, corner.rt, 0f)
    }

    @Test
    fun theOdinsTriggersOnBrakeAndGasAreReadAsTheyWere() {
        val pad = Pad(padWith(*sticks, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ, MotionEvent.AXIS_GAS, MotionEvent.AXIS_BRAKE))
        val reading = pad.report(MotionEvent.AXIS_GAS to 0.75f, MotionEvent.AXIS_BRAKE to 0.25f, MotionEvent.AXIS_Z to 0.5f)
        assertEquals(0.25f, reading.lt, 1e-6f)
        assertEquals(0.75f, reading.rt, 1e-6f)
        assertEquals(dead(0.5f), reading.rx, 1e-6f)
        assertEquals(
            listOf(PadPush(0, 63, 191)),
            pad.tell(arrayOf(MotionEvent.AXIS_GAS to 0.75f, MotionEvent.AXIS_BRAKE to 0.25f)),
        )
    }
}
