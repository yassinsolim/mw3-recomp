package com.mw2.recomp

import java.util.Random
import java.util.zip.GZIPInputStream
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.sin
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * GyroBias against a real trace (the Retroid Pocket Flip 2 lying on a table, whose game rotation vector turned the
 * view by itself) and against made-up ones: the phone held up, a hand's slow turn, a sensor whose fusion has no drift.
 */
class GyroBiasTest {

    private class Sample(val type: Int, val micros: Long, val v: FloatArray)

    /** What GyroInput does with each sample; returns the view's turn after [from] seconds, degrees a second right and down. */
    private class Replay(val learn: Boolean = true) {
        val bias = GyroBias()
        val look = GyroLook()
        private val correction = FloatArray(3)
        private val out = FloatArray(2)
        var learntAt = Float.NaN

        fun feed(samples: List<Sample>, from: Float = 0f, offsetMicros: Long = 0L): FloatArray {
            var right = 0.0
            var down = 0.0
            var first = Long.MIN_VALUE
            var last = 0L
            val start = samples[0].micros
            for (s in samples) {
                val micros = s.micros + offsetMicros
                val nanos = micros * 1000 + 1_000_000_000L
                val seconds = (s.micros - start) / 1e6f
                when (s.type) {
                    4 -> if (learn) bias.gyro(s.v[0], s.v[1], s.v[2], nanos)
                    1 -> if (learn) bias.accel(s.v[0], s.v[1], s.v[2], nanos)
                    15 -> {
                        bias.correction(correction)
                        val turned = look.turn(s.v[0], s.v[1], s.v[2], s.v[3], nanos, 0, out, correction)
                        if (learn && !look.vertical.isNaN()) bias.vertical(look.vertical, look.verticalSeconds, nanos)
                        if (bias.known && learntAt.isNaN()) learntAt = seconds
                        if (seconds >= from) {
                            if (first == Long.MIN_VALUE) first = micros
                            last = micros
                            if (turned) {
                                right += out[0]
                                down += out[1]
                            }
                        }
                    }
                }
            }
            val span = (last - first) / 1e6
            return floatArrayOf((right / span).toFloat(), (down / span).toFloat())
        }
    }

    private fun still(): List<Sample> {
        val stream = javaClass.classLoader!!.getResourceAsStream("gyro_still_flip2.csv.gz")!!
        return GZIPInputStream(stream).bufferedReader().readLines().filter { it.isNotEmpty() && it[0] != '#' }.map { line ->
            val p = line.split(',')
            Sample(p[0].toInt(), p[1].toLong(), FloatArray(p.size - 2) { p[it + 2].toFloat() })
        }
    }

    @Test
    fun theFlipLyingStillTurnsTheViewByItselfWithoutTheCorrection() {
        val drift = Replay(learn = false).feed(still())
        // Measured in the game: the view went 90 degrees to the left in 150 seconds.
        assertTrue("right ${drift[0]}", drift[0] < -0.3f)
    }

    @Test
    fun theFlipLyingStillStopsTurningOnceItsErrorIsLearnt() {
        val replay = Replay()
        val drift = replay.feed(still(), from = 5f)
        assertTrue("learnt at ${replay.learntAt}", replay.learntAt <= GyroBias.FIRST_STILL + 0.6f)
        assertTrue("right ${drift[0]}", abs(drift[0]) < 0.03f)
        assertTrue("down ${drift[1]}", abs(drift[1]) < 0.03f)
        // The trace's own gyroscope mean, degrees a second.
        assertEquals(0.86f, replay.bias.bias[0] * DEGREES, 0.05f)
        assertEquals(-0.44f, replay.bias.bias[1] * DEGREES, 0.05f)
        assertEquals(0.53f, replay.bias.bias[2] * DEGREES, 0.05f)
        assertEquals(1f, replay.bias.follows, 0.15f)
    }

    @Test
    fun aRestoredErrorCorrectsFromTheFirstSample() {
        val learnt = Replay()
        learnt.feed(still())
        val b = learnt.bias
        val replay = Replay(learn = false)
        replay.bias.restore(b.bias[0], b.bias[1], b.bias[2], b.follows, b.seconds)
        val drift = replay.feed(still())
        assertTrue("right ${drift[0]}", abs(drift[0]) < 0.03f)
    }

    @Test
    fun anErrorLearntFlatIsTakenOffAboutTheVerticalWhenThePhoneIsHeldUp() {
        // Mostly about the phone's Y: little of it is vertical lying flat, most of it held up.
        val b = floatArrayOf(0.3f / DEGREES, 2f / DEGREES, 0.5f / DEGREES)
        val flat = Replay()
        flat.feed(Phone(b, tilt = 0f).run(10f))
        assertTrue(flat.bias.known)
        val tilted = Phone(b, tilt = 60f)
        val before = Replay(learn = false).feed(tilted.run(20f))
        assertTrue("before ${before[0]}", abs(before[0]) > 1f)
        val after = Replay(learn = false).also {
            it.bias.restore(flat.bias.bias[0], flat.bias.bias[1], flat.bias.bias[2], flat.bias.follows, 10f)
        }.feed(tilted.run(20f))
        assertTrue("after ${after[0]} ${after[1]}", abs(after[0]) < 0.03f && abs(after[1]) < 0.03f)
    }

    @Test
    fun aSlowTurnInTheHandIsNotLearntAndStillTurnsTheView() {
        val b = floatArrayOf(0.86f / DEGREES, -0.44f / DEGREES, 0.53f / DEGREES)
        // Half a degree a second to the right, with a hand's tremor.
        val hand = Phone(b, tilt = 30f, pan = { -0.5f / DEGREES }, tremor = 0.5f / DEGREES)
        val replay = Replay()
        val turn = replay.feed(hand.run(30f))
        assertFalse(replay.bias.known)
        assertTrue("right ${turn[0]}", turn[0] > 0f)
    }

    @Test
    fun anUnevenSlowTurnWithoutTremorIsNotLearnt() {
        val b = floatArrayOf(0.2f / DEGREES, 0f, 0.3f / DEGREES)
        val uneven = Phone(b, tilt = 0f, pan = { t -> (0.7f + 0.5f * sin(t * 1.5f)) / DEGREES })
        val replay = Replay()
        replay.feed(uneven.run(30f))
        assertFalse(replay.bias.known)
    }

    @Test
    fun aTurnAfterTheErrorIsLearntDoesNotChangeIt() {
        val replay = Replay()
        replay.feed(still())
        val learnt = replay.bias.bias.copyOf()
        val hand = Phone(learnt.copyOf(), tilt = 20f, pan = { 1.5f / DEGREES }, tremor = 0.5f / DEGREES)
        replay.feed(hand.run(20f), offsetMicros = 60_000_000L)
        for (i in 0..2) assertEquals(learnt[i], replay.bias.bias[i], 1e-7f)
    }

    @Test
    fun aRotationVectorThatDoesNotDriftIsNotCorrected() {
        val b = floatArrayOf(0.86f / DEGREES, -0.44f / DEGREES, 0.53f / DEGREES)
        val fused = Phone(b, tilt = 0f, follows = 0f)
        val replay = Replay()
        val drift = replay.feed(fused.run(20f), from = 5f)
        assertTrue(replay.bias.known)
        assertEquals(0f, replay.bias.follows, 0.05f)
        assertTrue("right ${drift[0]}", abs(drift[0]) < 0.01f)
    }

    @Test
    fun aTurnFasterThanAnErrorIsNeverLearnt() {
        val b = floatArrayOf(0f, 0f, 4f / DEGREES)
        val replay = Replay()
        replay.feed(Phone(b, tilt = 0f).run(20f))
        assertFalse(replay.bias.known)
    }

    @Test
    fun aSteadySlowTiltIsNotLearnt() {
        // Leaning back by 0.4 degrees a second, smoothly: less than 0.3 degrees between two half seconds, so only the
        // stillness's own gravity tells it from an error (review, 24 Dec: it was learnt as 0.4 about the phone's X).
        val b = floatArrayOf(0.2f / DEGREES, -0.1f / DEGREES, 0.3f / DEGREES)
        val replay = Replay()
        replay.feed(tilting(b, 0.4f / DEGREES, 20f))
        assertFalse(replay.bias.known)
    }

    @Test
    fun aRestoredErrorGivesWayToThisSessionsStillness() {
        // Kept from a session that learnt it wrong (warmer, or from a turn), as trusted as it gets: 1 degree a second off
        // about Z.
        val truth = Replay().apply { feed(still()) }.bias
        val replay = Replay()
        replay.bias.restore(truth.bias[0], truth.bias[1], truth.bias[2] + 1f / DEGREES, 1f, 60f)
        replay.feed(still())
        // 40 seconds on the table: it counted as 3 of them (it counted as 60, and was still 0.6 off, before).
        assertEquals(truth.bias[2] * DEGREES, replay.bias.bias[2] * DEGREES, 0.1f)
    }

    @Test
    fun aBracedSlowPanIsTheKnownLimit() {
        // A hand that wavers less than a table's gyroscope allows, panning at an even 1 degree a second: no motion
        // sensor tells that from an error. It is learnt, and 30 seconds on the table take most of it back off.
        val b = floatArrayOf(0.86f / DEGREES, -0.44f / DEGREES, 0.53f / DEGREES)
        val braced = Phone(b, tilt = 0f, pan = { 1f / DEGREES }, tremor = 0.1f / DEGREES)
        val replay = Replay()
        replay.feed(braced.run(4f))
        assertTrue(replay.bias.known)
        assertEquals(1.53f, replay.bias.bias[2] * DEGREES, 0.1f)
        replay.feed(still(), offsetMicros = 10_000_000L)
        assertEquals(0.53f, replay.bias.bias[2] * DEGREES, 0.15f)
    }

    @Test
    fun aSavedErrorTheGyroscopeNoLongerHasIsNotTakenOff() {
        // Saved in a session before the phone's system calibrated its gyroscope; now it reads nothing lying still and
        // its rotation vector does not turn. 10 seconds on the table must stop the correction, or the view turns by
        // itself in the hand, where the still-taper does not hide it (review, 26 Dec: 0.11 degrees a second left).
        val replay = Replay()
        replay.bias.restore(0f, 0f, 0.5f / DEGREES, 1f, 60f)
        replay.feed(Phone(FloatArray(3), tilt = 0f).run(10f))
        val correction = FloatArray(3).also { replay.bias.correction(it) }
        assertEquals(0f, correction[2] * DEGREES, 0.05f)
    }

    @Test
    fun anErrorTheSystemTakesOutLaterInTheSessionStopsBeingTakenOff() {
        // Learnt in the first stillness, then the system's own calibration takes the error out of the gyroscope and of
        // the rotation vector: 20 seconds still after that must leave no correction (review, 26 Dec: 0.11 left).
        val b = floatArrayOf(0.3f / DEGREES, -0.2f / DEGREES, 0.5f / DEGREES)
        val replay = Replay()
        replay.feed(Phone(b, tilt = 0f).run(6f))
        assertEquals(1f, replay.bias.follows, 0.15f)
        replay.feed(Phone(FloatArray(3), tilt = 0f).run(20f), offsetMicros = 6_500_000L)
        val correction = FloatArray(3).also { replay.bias.correction(it) }
        assertEquals(0f, correction[2] * DEGREES, 0.05f)
    }

    /** Lying flat, then leaning back about the phone's X at [rate] radians a second, smoothly; its rotation vector follows. */
    private fun tilting(bias: FloatArray, rate: Float, seconds: Float): List<Sample> {
        val random = Random(11)
        val out = ArrayList<Sample>()
        val noise = 0.05f / DEGREES
        for (i in 0..(seconds * 200).toInt()) {
            val micros = i * 5_000L
            val angle = rate * i / 200f
            val up = floatArrayOf(0f, sin(angle), cos(angle))
            out += Sample(4, micros, floatArrayOf(
                bias[0] + rate + random.nextGaussian().toFloat() * noise,
                bias[1] + random.nextGaussian().toFloat() * noise,
                bias[2] + random.nextGaussian().toFloat() * noise,
            ))
            out += Sample(1, micros, FloatArray(3) { 9.81f * up[it] + random.nextGaussian().toFloat() * 0.007f })
            out += Sample(15, micros, floatArrayOf(sin(angle / 2), 0f, 0f, cos(angle / 2)))
        }
        return out
    }

    /**
     * A made-up phone: tilted [tilt] degrees about its X, turning about the vertical at [pan] (radians a second, at
     * a second), its gyroscope reading [bias] too, with [tremor] of hand shake (standard deviation, radians a second)
     * on top of the Flip's own noise; its rotation vector turns with [follows] of the error about the vertical.
     */
    private class Phone(
        val bias: FloatArray, val tilt: Float, val pan: (Float) -> Float = { 0f }, val tremor: Float = 0f,
        val follows: Float = 1f,
    ) {
        fun run(seconds: Float): List<Sample> {
            val random = Random(7)
            val out = ArrayList<Sample>()
            val half = tilt / DEGREES / 2
            val tx = sin(half)
            val tw = cos(half)
            // The vertical in the phone's axes (the same whatever the turn about it).
            val up = floatArrayOf(0f, 2f * tw * tx, 1f - 2f * tx * tx)
            val alongUp = bias[0] * up[0] + bias[1] * up[1] + bias[2] * up[2]
            var yaw = 0.0
            val noise = 0.05f / DEGREES
            for (i in 0..(seconds * 200).toInt()) {
                val t = i / 200f
                val micros = i * 5_000L
                val panRate = pan(t)
                out += Sample(4, micros, FloatArray(3) {
                    bias[it] + panRate * up[it] + random.nextGaussian().toFloat() * (noise + tremor)
                })
                out += Sample(1, micros, FloatArray(3) {
                    9.81f * up[it] + random.nextGaussian().toFloat() * (0.007f + tremor * 2f)
                })
                // The turn about the world's vertical, then the tilt.
                val yw = cos(yaw / 2).toFloat()
                val yz = sin(yaw / 2).toFloat()
                out += Sample(15, micros, floatArrayOf(yw * tx, yz * tx, yz * tw, yw * tw))
                yaw += (panRate + follows * alongUp) * 0.005
            }
            return out
        }
    }

    private companion object {
        const val DEGREES = 57.29578f
    }
}
