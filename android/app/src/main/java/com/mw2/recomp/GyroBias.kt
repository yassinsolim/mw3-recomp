package com.mw2.recomp

import kotlin.math.abs
import kotlin.math.sqrt

/**
 * A gyroscope's constant error, learnt while the phone is lying still, so that the view does not turn by itself.
 *
 * The game rotation vector (GyroInput) corrects the phone's tilt with the accelerometer, but nothing tells it which way
 * is north, so whatever the gyroscope reads about the vertical while the phone is still is taken as a turn. A gyroscope
 * the system calibrates reads nearly nothing there. The Retroid Pocket Flip 2's does not: its "calibrated" gyroscope
 * is the raw one (its bias is reported as 0), which reads 0.86, -0.44 and 0.53 degrees a second lying flat on a table,
 * and its game rotation vector turned 0.58 degrees a second about the vertical: the 0.53 of the phone's Z and a little
 * of its X, which is the gyroscope's error along the vertical exactly (24 Dec, 150 s on a table).
 *
 * So the error is learnt as the gyroscope's own three numbers, from the gyroscope itself, and only while the phone is
 * clearly still: in every half second the gyroscope wavers less than [GYRO_WOBBLE] (0.05 a second on the table; a
 * hand, even one holding as still as it can, wavers several times that), the accelerometer less than [ACCEL_WOBBLE]
 * (0.007 on the table) and points the same way within 0.3 degrees of the half second before and of the
 * stillness so far, the turn it reads is below
 * [MAX_BIAS], and each half second's mean is within [STEADY] of the mean so far (an error is constant; a hand's slow
 * turn is not). [FIRST_STILL] seconds of that learn it the first time, [STILL] after that, and a longer stillness keeps
 * refining it. What it learns of the vertical then follows the phone's tilt: the vertical is a different mix of the
 * gyroscope's three axes when the phone is held up.
 *
 * Whether the game rotation vector turns with the gyroscope's error at all is learnt in the same stillness: on a phone
 * whose fusion takes the error out itself the rotation vector does not turn, and nothing is taken off ([follows] stays
 * 0). Taking off what a sensor does not have would turn the view the other way.
 *
 * Nothing here is a setting: a phone that has no error, or whose error the system already removes, learns 0. A turn
 * of the phone that is perfectly smooth and slower than [MAX_BIAS], with no tremor at all (a phone on a turntable),
 * cannot be told from an error by any motion sensor; a hand is never that smooth.
 */
class GyroBias {

    /** The learnt error, radians a second about the phone's X, Y and Z; zero until [known]. */
    val bias = FloatArray(3)

    /** How much of the gyroscope's error the rotation vector turns with: 0 (none, or not yet seen) to 1. */
    var follows = 0f
        private set

    /** Whether an error has been learnt (or restored). */
    var known = false
        private set

    /** Seconds of stillness the learnt error rests on, at most [TRUSTED]. */
    var seconds = 0f
        private set

    // The half second being gathered.
    private var windowStart = 0L
    private var windowEnd = 0L
    private val gyroSum = DoubleArray(3)
    private val gyroSquares = DoubleArray(3)
    private var gyroCount = 0
    private val accelSum = DoubleArray(3)
    private val accelSquares = DoubleArray(3)
    private var accelCount = 0
    private var verticalSum = 0.0
    private var verticalSeconds = 0.0

    // The stillness so far: the sum of its half seconds' means.
    private val runGyro = DoubleArray(3)
    private val runAccel = DoubleArray(3)
    private var runVertical = 0.0
    private var runVerticalSeconds = 0.0
    private var runWindows = 0
    private val lastUp = FloatArray(3)
    private var haveLastUp = false

    /**
     * Puts back what an earlier session learnt. It counts for no more than [FIRST_STILL] seconds of stillness, however
     * long it was learnt over: the phone may be warmer or colder now, and the value may have been learnt from a turn
     * no sensor could tell from stillness, so this session's own stillness soon outweighs it.
     */
    @Synchronized
    fun restore(x: Float, y: Float, z: Float, follows: Float, seconds: Float) {
        if (!(abs(x) < MAX_BIAS && abs(y) < MAX_BIAS && abs(z) < MAX_BIAS) || !(follows in 0f..1f) || !(seconds > 0f)) return
        bias[0] = x
        bias[1] = y
        bias[2] = z
        this.follows = follows
        this.seconds = seconds.coerceAtMost(FIRST_STILL)
        known = true
    }

    /** The error to take off the rotation vector's turn: the gyroscope's, as far as the rotation vector turns with it. */
    @Synchronized
    fun correction(out: FloatArray) {
        val share = if (known) follows else 0f
        out[0] = bias[0] * share
        out[1] = bias[1] * share
        out[2] = bias[2] * share
    }

    /** One gyroscope sample, radians a second, at [nanos]. */
    @Synchronized
    fun gyro(x: Float, y: Float, z: Float, nanos: Long) {
        close(nanos)
        gyroSum[0] += x.toDouble(); gyroSum[1] += y.toDouble(); gyroSum[2] += z.toDouble()
        gyroSquares[0] += x.toDouble() * x; gyroSquares[1] += y.toDouble() * y; gyroSquares[2] += z.toDouble() * z
        gyroCount++
    }

    /** One accelerometer sample, metres a second squared, at [nanos]. */
    @Synchronized
    fun accel(x: Float, y: Float, z: Float, nanos: Long) {
        close(nanos)
        accelSum[0] += x.toDouble(); accelSum[1] += y.toDouble(); accelSum[2] += z.toDouble()
        accelSquares[0] += x.toDouble() * x; accelSquares[1] += y.toDouble() * y; accelSquares[2] += z.toDouble() * z
        accelCount++
    }

    /** What the rotation vector turned about the vertical (radians, anticlockwise from above) over [seconds], as it reported it. */
    @Synchronized
    fun vertical(radians: Float, seconds: Float, nanos: Long) {
        close(nanos)
        verticalSum += radians
        verticalSeconds += seconds
    }

    /** Starts over (the sensors stopped): a stillness is not carried across a gap. */
    @Synchronized
    fun pause() {
        windowStart = 0L
        clearWindow()
        breakRun()
    }

    /**
     * What has been learnt, to keep: x, y, z, [follows] and [seconds], or null when nothing is [known]. Read in one
     * go, so a sensor thread that is starting again cannot change it halfway.
     */
    @Synchronized
    fun snapshot(): FloatArray? = if (known) floatArrayOf(bias[0], bias[1], bias[2], follows, seconds) else null

    private fun close(nanos: Long) {
        if (windowStart == 0L || nanos < windowStart) {
            windowStart = nanos
            windowEnd = nanos
            clearWindow()
            return
        }
        // A gap in the samples is not stillness.
        if (nanos - windowEnd > GAP_NANOS) {
            windowStart = nanos
            windowEnd = nanos
            clearWindow()
            breakRun()
            return
        }
        windowEnd = nanos
        if (nanos - windowStart < WINDOW_NANOS) return
        judge()
        windowStart = nanos
        clearWindow()
    }

    private fun judge() {
        if (gyroCount < MIN_SAMPLES || accelCount < MIN_ACCEL_SAMPLES) {
            breakRun()
            return
        }
        val gyroMean = FloatArray(3)
        val accelMean = FloatArray(3)
        var still = true
        for (i in 0..2) {
            val g = gyroSum[i] / gyroCount
            val a = accelSum[i] / accelCount
            gyroMean[i] = g.toFloat()
            accelMean[i] = a.toFloat()
            if (sqrt(maxOf(0.0, gyroSquares[i] / gyroCount - g * g)) > GYRO_WOBBLE) still = false
            if (sqrt(maxOf(0.0, accelSquares[i] / accelCount - a * a)) > ACCEL_WOBBLE) still = false
            if (abs(g) > MAX_BIAS) still = false
        }
        val gravity = sqrt(accelMean[0] * accelMean[0] + accelMean[1] * accelMean[1] + accelMean[2] * accelMean[2])
        if (gravity !in MIN_GRAVITY..MAX_GRAVITY) still = false
        val up = FloatArray(3) { accelMean[it] / gravity }
        if (still && haveLastUp) {
            val dot = up[0] * lastUp[0] + up[1] * lastUp[1] + up[2] * lastUp[2]
            if (dot < COS_TILT) still = false
        }
        up.copyInto(lastUp)
        haveLastUp = true
        // And within [TILT] of the stillness's own gravity: a steady slow tilt moves less than that between two half
        // seconds (up to 0.6 degrees a second) but not over the seconds a lesson takes. On a table it moves 0.02.
        if (still && runWindows > 0) {
            val runGravity = sqrt(runAccel[0] * runAccel[0] + runAccel[1] * runAccel[1] + runAccel[2] * runAccel[2])
            val dot = (up[0] * runAccel[0] + up[1] * runAccel[1] + up[2] * runAccel[2]) / runGravity
            if (dot < COS_TILT) still = false
        }
        if (still && runWindows > 0) {
            for (i in 0..2) {
                if (abs(gyroMean[i] - runGyro[i] / runWindows) > STEADY) still = false
            }
        }
        if (!still) {
            breakRun()
            return
        }
        for (i in 0..2) {
            runGyro[i] += gyroMean[i].toDouble()
            runAccel[i] += accelMean[i].toDouble()
        }
        runVertical += verticalSum
        runVerticalSeconds += verticalSeconds
        runWindows++
        val runSeconds = runWindows * WINDOW_SECONDS
        val needed = if (learnt) 0f else if (known) STILL else FIRST_STILL
        if (runSeconds + 1e-3f < needed) return
        // The stillness's first lesson takes all of it; each further half second of it adds its own.
        val mean = FloatArray(3) { (runGyro[it] / runWindows).toFloat() }
        val taught = if (learnt) WINDOW_SECONDS else runSeconds
        val weight = if (!known) 1f else maxOf(taught / (seconds + taught), WINDOW_SECONDS / TRUSTED)
        for (i in 0..2) bias[i] += ((if (learnt) gyroMean[i] else mean[i]) - bias[i]) * weight
        seconds = minOf(TRUSTED, if (known) seconds + taught else taught)
        known = true
        learnt = true
        // How much the rotation vector turned about the vertical, against what the learnt error would turn it by there:
        // so what is taken off is what this stillness saw it turn by. Judged against the stillness's own mean instead,
        // an error the gyroscope has lost (the system calibrated it, or a saved value is stale) left [follows] where it
        // was, and the learnt value, which this stillness only slowly wears down, went on being taken off a rotation
        // vector that no longer turned.
        val runGravity = sqrt(runAccel[0] * runAccel[0] + runAccel[1] * runAccel[1] + runAccel[2] * runAccel[2])
        if (runGravity > 0 && runVerticalSeconds > 0) {
            val alongUp = (bias[0] * runAccel[0] + bias[1] * runAccel[1] + bias[2] * runAccel[2]) / runGravity
            if (abs(alongUp) > MIN_ALONG_UP) {
                follows = (runVertical / runVerticalSeconds / alongUp).toFloat().coerceIn(0f, 1f)
            }
        }
    }

    // Whether this stillness has already been learnt from.
    private var learnt = false

    private fun breakRun() {
        for (i in 0..2) {
            runGyro[i] = 0.0
            runAccel[i] = 0.0
        }
        runVertical = 0.0
        runVerticalSeconds = 0.0
        runWindows = 0
        learnt = false
    }

    private fun clearWindow() {
        for (i in 0..2) {
            gyroSum[i] = 0.0; gyroSquares[i] = 0.0; accelSum[i] = 0.0; accelSquares[i] = 0.0
        }
        gyroCount = 0
        accelCount = 0
        verticalSum = 0.0
        verticalSeconds = 0.0
    }

    companion object {
        private const val DEGREES = 57.29578f
        const val WINDOW_SECONDS = 0.5f
        private const val WINDOW_NANOS = 500_000_000L
        private const val GAP_NANOS = 100_000_000L
        private const val MIN_SAMPLES = 40
        private const val MIN_ACCEL_SAMPLES = 10
        /** Seconds of stillness that learn the error the first time, and later. */
        const val FIRST_STILL = 3f
        const val STILL = 2f
        /** Seconds of stillness after which a further half second counts as little as it will (1/120 of the error). */
        private const val TRUSTED = 60f
        /** What the gyroscope may waver in half a second, radians a second (0.2 degrees). */
        const val GYRO_WOBBLE = 0.2f / DEGREES
        /** And the accelerometer, metres a second squared. */
        const val ACCEL_WOBBLE = 0.03f
        /** How far gravity may move from one half second to the next (0.3 degrees). */
        private val COS_TILT = kotlin.math.cos(0.3f / DEGREES)
        private const val MIN_GRAVITY = 8.8f
        private const val MAX_GRAVITY = 10.8f
        /** The largest error believed (3 degrees a second); a faster reading is a turn. */
        const val MAX_BIAS = 3f / DEGREES
        /** How far a half second's mean may be from the stillness's (0.1 degrees a second). */
        const val STEADY = 0.1f / DEGREES
        /** The error along the vertical below which whether the rotation vector follows it is not judged (0.1 degrees a second). */
        private const val MIN_ALONG_UP = 0.1f / DEGREES
    }
}
