package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Which of the phone and the controllers the title's rumble is felt in, as
 * pads come, are played with and go: each with vibrators that write down
 * what they were asked.
 */
class RumbleRouteTest {
    private class Recorder(override val twoMotors: Boolean) : RumbleOutput {
        val said = mutableListOf<String>()
        override fun start(low: Int, high: Int, millis: Long) { said.add("$low/$high") }
        override fun cancel() { said.add("cancel") }
        fun taken(): List<String> = said.toList().also { said.clear() }
    }

    private val phone = Recorder(twoMotors = false)
    private val xbox = Recorder(twoMotors = true)
    private val single = Recorder(twoMotors = false)

    /** The motors by device id; an id that is not here is a pad without one. */
    private val motors = hashMapOf(7 to xbox, 8 to single)
    private val asked = mutableListOf<Int>()
    private val route = RumbleRoute(phone) { asked.add(it); motors[it] }

    private val full = 0xFFFF
    private val half = 0x8000

    @Test
    fun withoutAControllerThePhoneHasTheFasterOfTheTwoSpeeds() {
        route.set(0, half, full)
        route.drive(0)
        assertEquals(listOf("255/255"), phone.taken())
        route.set(100, 0, 0)
        assertEquals(RumbleMotor.NOT_YET, route.drive(100))
        assertEquals(listOf("cancel"), phone.taken())
        assertTrue(asked.isEmpty())
    }

    @Test
    fun aControllerWithMotorsHasItsOwnSpeedForEachAndThePhoneNothing() {
        assertTrue(route.padUsed(7))
        phone.taken()
        route.set(0, half, full)
        route.drive(0)
        assertEquals(listOf("127/255"), xbox.taken())
        // The light motor alone at rest: the heavy one goes on by itself.
        route.set(100, half, 0)
        route.drive(100)
        assertEquals(listOf("127/0"), xbox.taken())
        assertTrue(phone.taken().isEmpty())
    }

    @Test
    fun theLightMotorStartsAtOnceWhileTheHeavyOneRunsFaster() {
        route.padUsed(7)
        route.set(0, full, 0)
        route.drive(0)
        route.set(10, full, half)
        route.drive(10)
        assertEquals(listOf("255/0", "255/127"), xbox.taken())
    }

    @Test
    fun aControllerWithoutMotorsIsPlayedWithThePhones() {
        assertFalse(route.padUsed(3))
        assertSame(phone, route.output)
        route.set(0, full, 0)
        route.drive(0)
        assertEquals(listOf("255/255"), phone.taken())
    }

    @Test
    fun aFingerOnTheScreenTakesTheRumbleBackAndAPressGivesItAgain() {
        route.padUsed(7)
        assertTrue(route.touched())
        assertSame(phone, route.output)
        assertFalse("already there", route.touched())
        assertTrue(route.padUsed(7))
        assertSame(xbox, route.output)
        assertEquals("a pad is asked for its motors once", listOf(7), asked)
    }

    @Test
    fun whatRunsStopsOnTheOneAndGoesOnOnTheOther() {
        route.set(0, half, full)
        route.drive(0)
        phone.taken()
        route.padUsed(7)
        assertEquals(listOf("cancel"), phone.taken())
        route.drive(10)
        assertEquals(listOf("127/255"), xbox.taken())
        route.touched()
        assertEquals(listOf("cancel"), xbox.taken())
        route.drive(20)
        assertEquals(listOf("255/255"), phone.taken())
    }

    @Test
    fun aControllerThatGoesLeavesItsRumbleToThePhone() {
        route.padUsed(7)
        route.set(0, full, full)
        route.drive(0)
        phone.taken()
        assertTrue(route.padGone(7))
        route.drive(10)
        assertEquals(listOf("255/255"), phone.taken())
    }

    @Test
    fun aControllerThatIsNotPlayedWithGoesWithoutAChange() {
        route.padUsed(7)
        route.padUsed(8)
        assertSame(single, route.output)
        assertFalse(route.padGone(7))
        assertSame(single, route.output)
    }

    @Test
    fun aControllerThatComesBackIsAskedAgainUnderANewIdOrItsOld() {
        route.padUsed(7)
        route.padGone(7)
        // Back under a new id, as a Bluetooth pad that slept is.
        val back = Recorder(twoMotors = true)
        motors[12] = back
        assertTrue(route.padUsed(12))
        assertSame(back, route.output)
        route.padGone(12)
        // Another pad under an id that had motors has none.
        motors.remove(7)
        assertFalse(route.padUsed(7))
        assertSame(phone, route.output)
        assertEquals(listOf(7, 12, 7), asked)
    }

    @Test
    fun aHeldSpeedIsRenewedOnTheController() {
        route.padUsed(7)
        route.set(0, full, 0)
        assertEquals(RumbleMotor.RENEW_MILLIS, route.drive(0))
        route.drive(RumbleMotor.RENEW_MILLIS)
        assertEquals(listOf("255/0", "255/0"), xbox.taken())
    }

    @Test
    fun stoppingIsStillnessUntilTheTitleSaysOtherwise() {
        route.padUsed(7)
        phone.taken()
        route.set(0, full, full)
        route.drive(0)
        xbox.taken()
        route.stop()
        assertEquals(listOf("cancel"), xbox.taken())
        assertEquals(RumbleMotor.NOT_YET, route.drive(50))
        route.touched()
        route.drive(60)
        assertEquals(listOf<String>(), phone.taken())
    }

    @Test
    fun aPhoneWithoutAVibratorStillHasAControllers() {
        val none = RumbleRoute(null) { motors[it] }
        none.set(0, full, full)
        assertEquals(RumbleMotor.NOT_YET, none.drive(0))
        assertNull(none.output)
        none.padUsed(7)
        none.drive(5)
        assertEquals(listOf("255/255"), xbox.taken())
    }

    @Test
    fun theLowestIdIsTheHeavyMotorAndOneAtRestIsLeftOut() {
        assertEquals(listOf(0 to 200, 1 to 90), RumbleRoute.amplitudes(listOf(1, 0), 200, 90))
        assertEquals(listOf(1 to 90), RumbleRoute.amplitudes(listOf(0, 1), 0, 90))
        assertEquals(listOf(4 to 200), RumbleRoute.amplitudes(listOf(4), 90, 200))
        // A pad with more, such as one with motors in its triggers: the first two.
        assertEquals(listOf(0 to 10, 1 to 20), RumbleRoute.amplitudes(listOf(0, 1, 2, 3), 10, 20))
        assertEquals(emptyList<Pair<Int, Int>>(), RumbleRoute.amplitudes(emptyList(), 10, 20))
    }
}
