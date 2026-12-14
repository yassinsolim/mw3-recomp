package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

/**
 * Which two of a pad's Z, RZ, RX and RY are its triggers, from how the axes behave (TriggerLearner). The numbers
 * are what Android reports of them: -1 to 1 for all four; 0 for an axis that has not reported yet, whatever it
 * rests at; a trigger at -1 once it has reported, a stick near 0.
 */
class TriggerLearnerTest {
    /** One pad: what each of the four axes reports now, and the learner that is told every report. */
    private class Pad {
        val learner = TriggerLearner(AxisRange(-1f, 1f), AxisRange(-1f, 1f), AxisRange(-1f, 1f), AxisRange(-1f, 1f))
        private var z = 0f
        private var rz = 0f
        private var rx = 0f
        private var ry = 0f

        /** A report that changes the axes named and leaves the others as they were; what the learner makes of it. */
        fun report(z: Float = this.z, rz: Float = this.rz, rx: Float = this.rx, ry: Float = this.ry): AxisPair? {
            this.z = z
            this.rz = rz
            this.rx = rx
            this.ry = ry
            learner.observe(z, rz, rx, ry)
            return learner.pair
        }

        fun again(times: Int, report: () -> AxisPair?): AxisPair? {
            var last: AxisPair? = null
            repeat(times) { last = report() }
            return last
        }
    }

    @Test
    fun aPadThatHasReportedNothingIsNotKnown() {
        val pad = Pad()
        repeat(50) { assertNull(pad.report()) }
    }

    @Test
    fun triggersOnZAndRZAreKnownOnceBothHaveBeenPulledAndLetGoAndTwoReportsMoreHaveComeIn() {
        val pad = Pad()
        // The right trigger: its first report leaves the bottom, the last goes back to it. The left has not reported.
        pad.report(rz = -0.98f)
        pad.report(rz = 0.3f)
        pad.report(rz = 1f)
        assertNull(pad.report(rz = -1f))
        // The left trigger, and a stick that moves (RX) while it is down and after.
        pad.report(z = -0.97f)
        pad.report(z = 0.4f)
        pad.report(z = 1f)
        assertNull(pad.report(z = -1f))
        assertNull(pad.report(rx = 0.01f))
        assertEquals(AxisPair.ZRZ, pad.report(rx = 0.02f))
    }

    @Test
    fun oneTriggerPulledAndLetGoIsNotEnoughWhileTheOtherHasNeverReported() {
        val pad = Pad()
        pad.report(rz = -0.98f)
        pad.report(rz = 1f)
        pad.report(rz = -1f)
        // Z still says 0, the middle of its range: it may be a stick that has not moved.
        repeat(30) { assertNull(pad.report(rx = 0.01f * it)) }
    }

    @Test
    fun triggersOnRXAndRYAreKnownAndTheRightStickOnZAndRZIsNeverTakenForThem() {
        val pad = Pad()
        // A PlayStation-style pad: the right stick, on Z and RZ, reports from the start, near the middle.
        pad.report(z = 0.004f, rz = 0.004f)
        // Pushed all the way left, all the way up, to the corner of a round gate.
        repeat(20) { assertNull(pad.report(z = -1f, rz = 0.1f)) }
        repeat(20) { assertNull(pad.report(z = 0.05f, rz = -1f)) }
        repeat(20) { assertNull(pad.report(z = -0.7f, rz = -0.7f)) }
        repeat(20) { assertNull(pad.report(z = 0.004f, rz = 0.004f)) }
        // L2 and R2 pulled and let go, then the stick moves a little.
        pad.report(rx = -0.99f)
        pad.report(rx = 0.8f)
        pad.report(rx = -1f)
        pad.report(ry = -0.99f)
        pad.report(ry = 1f)
        assertNull(pad.report(ry = -1f))
        assertNull(pad.report(z = 0.01f))
        assertEquals(AxisPair.RXRY, pad.report(z = 0.02f))
    }

    @Test
    fun aStickPushedToAnExtremeIsNotATriggerHoweverLongItIsHeld() {
        val pad = Pad()
        repeat(100) { assertNull(pad.report(z = -1f, rz = 0.02f)) }
        repeat(100) { assertNull(pad.report(z = 0.02f, rz = -1f)) }
        repeat(100) { assertNull(pad.report(rx = -1f, ry = 0.02f)) }
    }

    @Test
    fun bothAxesAtTheBottomForTwoReportsOnlyAreNotEnough() {
        val pad = Pad()
        assertNull(pad.report(z = -1f, rz = -1f))
        assertNull(pad.report(z = -1f, rz = -1f))
        assertNull(pad.report(z = 0.004f, rz = 0.004f))
        assertNull(pad.report(z = -1f, rz = -1f))
        assertNull(pad.report(z = -1f, rz = -1f))
    }

    @Test
    fun bothPairsAtTheBottomAtOnceAreNotTold() {
        val pad = Pad()
        repeat(10) { assertNull(pad.report(-1f, -1f, -1f, -1f)) }
    }

    @Test
    fun aPadThatReportsItsTriggersAtRestFromTheFirstReportIsKnownAtOnceOnEitherPair() {
        val zrz = Pad()
        assertNull(zrz.report(z = -1f, rz = -1f))
        assertNull(zrz.report(rx = 0.1f))
        assertEquals(AxisPair.ZRZ, zrz.report(rx = 0.2f))
        val rxry = Pad()
        assertNull(rxry.report(rx = -1f, ry = -1f))
        assertNull(rxry.report(z = 0.1f))
        assertEquals(AxisPair.RXRY, rxry.report(z = 0.2f))
    }

    @Test
    fun aStickHeldInTheCornerOfASquareGateIsTakenBackWhenItComesToRest() {
        val pad = Pad()
        // Pushed into the corner before anything else was seen of the pad: it passes for triggers at rest.
        assertNull(pad.report(z = -1f, rz = -1f))
        assertNull(pad.report(z = -1f, rz = -1f))
        assertEquals(AxisPair.ZRZ, pad.report(z = -1f, rz = -1f))
        // It comes back to the middle and rests there: nine reports are not yet ten.
        assertEquals(AxisPair.ZRZ, pad.again(9) { pad.report(z = 0.01f, rz = -0.01f) })
        assertNull(pad.report(z = 0.01f, rz = -0.01f))
        // Never taken for triggers again, in the corner or anywhere.
        assertNull(pad.again(10) { pad.report(z = -1f, rz = -1f) })
        pad.report(z = 0.01f, rz = -0.01f)
        // The other pair may still show it is the triggers.
        pad.report(rx = -0.99f)
        pad.report(rx = 1f)
        pad.report(rx = -1f)
        pad.report(ry = -0.99f)
        pad.report(ry = 1f)
        assertNull(pad.report(ry = -1f))
        assertNull(pad.report(z = 0.02f))
        assertEquals(AxisPair.RXRY, pad.report(z = 0.03f))
    }

    @Test
    fun aPairThatHasRestedInTheMiddleIsNeverTakenForTheTriggers() {
        val pad = Pad()
        assertNull(pad.again(10) { pad.report(z = 0.004f, rz = 0.004f) })
        assertNull(pad.again(10) { pad.report(z = -1f, rz = -1f) })
    }

    @Test
    fun anAxisThatHasNeverReportedIsNotTheMiddleOfAStick() {
        // Z and RZ say 0 from the start and a trigger at rest sends nothing: that does not make them a stick,
        // or the triggers would be given up before they were ever pulled.
        val pad = Pad()
        repeat(100) { pad.report(rx = 0.01f * (it % 7)) }
        pad.report(rz = -0.98f)
        pad.report(rz = 1f)
        pad.report(rz = -1f)
        pad.report(z = -0.97f)
        pad.report(z = 1f)
        pad.report(z = -1f)
        pad.report(rx = 0.01f)
        assertEquals(AxisPair.ZRZ, pad.report(rx = 0.02f))
    }

    @Test
    fun bothTriggersHeldHalfWayForTenReportsAreTakenForAStickAndGivenUp() {
        val pad = Pad()
        pad.report(z = -1f, rz = -1f)
        pad.report(z = -1f, rz = -1f)
        assertEquals(AxisPair.ZRZ, pad.report(z = -1f, rz = -1f))
        assertEquals(AxisPair.ZRZ, pad.again(9) { pad.report(z = 0.01f, rz = 0.01f) })
        assertNull(pad.report(z = 0.01f, rz = 0.01f))
    }

    @Test
    fun theFractionIsOfTheAxesOwnRange() {
        val learner = TriggerLearner(AxisRange(-1f, 1f), AxisRange(0f, 1f), AxisRange(-1f, 1f), AxisRange(-1f, 1f))
        assertEquals(0f, learner.fraction(android.view.MotionEvent.AXIS_Z, -1f), 1e-6f)
        assertEquals(0.5f, learner.fraction(android.view.MotionEvent.AXIS_Z, 0f), 1e-6f)
        assertEquals(1f, learner.fraction(android.view.MotionEvent.AXIS_Z, 1f), 1e-6f)
        assertEquals(0.25f, learner.fraction(android.view.MotionEvent.AXIS_RZ, 0.25f), 1e-6f)
        // An axis that is not one of the four has no say.
        assertEquals(0f, learner.fraction(android.view.MotionEvent.AXIS_X, 1f), 0f)
    }
}
