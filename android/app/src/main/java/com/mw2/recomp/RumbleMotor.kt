package com.mw2.recomp

/**
 * A vibrator driven as the console's rumble motors.
 *
 * The title sets the motors once a frame (XamInputSetState), and a shot's
 * rumble is a curve that falls a little every frame: Call of Duty 4's M4 in
 * The Bog, traced on Windows (MW2_RUMBLE_TRACE), is 30 frames from full speed
 * to rest, a new speed each one. Starting a new vibration for each of them
 * stops and restarts the phone's motor 60 to 120 times a second, which is
 * felt as a stutter rather than a curve. So a speed that rises (a shot) starts
 * at once, a fall to rest stops at once, and a speed that only falls is
 * applied at most every [STEP_MILLIS], the vibration already running carrying
 * on in between. A 360 motor keeps its speed until the next call; a one-shot
 * vibration ends by itself, so a speed held for longer than [ONE_SHOT_MILLIS]
 * is started again before it ends: sustained fire holds the heavy motor at
 * full speed for as long as the trigger is (1.5 s for a 1.5 s burst on the
 * Flip 2), and the app's single 160 ms vibration left the rest of it still.
 * The caller stops it when the game goes to the background ([reset]); a title
 * that stops calling without that (hung) is let go [HOLD_MILLIS] after it
 * last changed its speed.
 *
 * A phone has one motor, which runs at the faster of the title's two speeds;
 * a controller can have both ([moveTo]), and then each has its own.
 *
 * Pure arithmetic over times the caller gives: the caller tells [set] each
 * speed, asks [poll] what to do now, and calls again at [nextAt].
 */
class RumbleMotor {
    private var twoMotors = false
    private var speedLow = 0            // the title's speeds, as it gave them
    private var speedHigh = 0
    private var targetLow = 0           // the amplitudes they ask for, 0 at rest; the same two for one motor
    private var targetHigh = 0
    private var startedAt = 0L          // when the vibration running was started
    private var setAt = 0L              // when the title last changed its speed

    /** The amplitudes of the vibration running, the heavy motor's and the light one's: both 0 for none. */
    var low = 0
        private set
    var high = 0
        private set

    private val atRest: Boolean get() = targetLow == 0 && targetHigh == 0
    private val playing: Boolean get() = low != 0 || high != 0
    private val rises: Boolean get() = !playing || targetLow > low || targetHigh > high
    private val falls: Boolean get() = targetLow != low || targetHigh != high

    /** The title's speeds at [now], 0..65535: the heavy low-frequency motor's and the light one's. */
    fun set(now: Long, lowFrequency: Int, highFrequency: Int = lowFrequency) {
        speedLow = lowFrequency
        speedHigh = highFrequency
        if (aim()) setAt = now
    }

    /**
     * From now on another vibrator is driven, with both motors or one. Nothing
     * runs there yet, so the speed the title is holding starts at the next
     * [poll]; what runs on the old one is the caller's to cancel.
     */
    fun moveTo(twoMotors: Boolean) {
        this.twoMotors = twoMotors
        low = 0
        high = 0
        aim()
    }

    /** The targets from the speeds; whether they changed. */
    private fun aim(): Boolean {
        var wantLow = amplitudeOf(speedLow)
        var wantHigh = amplitudeOf(speedHigh)
        if (!twoMotors) {
            wantLow = maxOf(wantLow, wantHigh)
            wantHigh = wantLow
        }
        if (wantLow == targetLow && wantHigh == targetHigh) return false
        targetLow = wantLow
        targetHigh = wantHigh
        return true
    }

    /**
     * What to do at [now]: [NOTHING], [CANCEL], or the faster motor's
     * amplitude (1..255) for a vibration of [ONE_SHOT_MILLIS], at [low] and
     * [high], to start in place of the one running.
     */
    fun poll(now: Long): Int {
        if (atRest) {
            if (!playing) return NOTHING
            low = 0
            high = 0
            return CANCEL
        }
        val due = when {
            rises -> true
            falls -> now - startedAt >= STEP_MILLIS
            else -> now - startedAt >= RENEW_MILLIS && now - setAt < HOLD_MILLIS
        }
        if (!due) return NOTHING
        low = targetLow
        high = targetHigh
        startedAt = now
        return maxOf(low, high)
    }

    /** When [poll] has something to do next without a new [set], or [NOT_YET]. */
    fun nextAt(): Long = when {
        atRest -> if (!playing) NOT_YET else startedAt
        rises -> startedAt
        falls -> startedAt + STEP_MILLIS
        startedAt + RENEW_MILLIS < setAt + HOLD_MILLIS -> startedAt + RENEW_MILLIS
        else -> NOT_YET
    }

    /** At rest at once, nothing running: the activity is going or the setting was turned off. */
    fun reset() {
        speedLow = 0
        speedHigh = 0
        targetLow = 0
        targetHigh = 0
        low = 0
        high = 0
    }

    companion object {
        /** How long each vibration runs unless replaced: the app's since the first Android build. */
        const val ONE_SHOT_MILLIS = 160L

        /** The shortest time between two vibrations for a speed that only falls: three frames at 60. */
        const val STEP_MILLIS = 50L

        /** A held speed is started again this long into its vibration, before that one ends. */
        const val RENEW_MILLIS = 120L

        /** How long a speed the title stopped changing is held for. */
        const val HOLD_MILLIS = 10_000L

        const val NOTHING = -1
        const val CANCEL = 0
        const val NOT_YET = Long.MAX_VALUE

        /** The vibrator's amplitude for a motor speed: 0 at rest, else 1..255. */
        fun amplitudeOf(strength: Int): Int =
            if (strength <= 0) 0 else (strength * 255 / 65535).coerceIn(1, 255)
    }
}
