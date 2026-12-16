package com.mw2.recomp

import kotlin.math.hypot

/**
 * "Double-tap the look area to sprint" (Prefs.lookSprint, off unless the
 * player turns it on): a tap on the look area and, within [DOUBLE_TAP_MILLIS]
 * of its coming up and no further from it than the caller's reach, a second
 * touch going down there, presses the game's sprint (the left stick's click)
 * for [PRESS_MILLIS]. One click is what the titles want: they sprint from it
 * until the player stops or fires.
 *
 * Only the button is added. The second touch is a finger on the look area
 * like any other and turns the view by exactly what it moves, so a player
 * can tap, touch again and keep the thumb down to steer the run; the first
 * tap is a tap like any other too, and fires if "Tap the look area to fire"
 * is on. A press that is held, or one that moves, is not a tap and arms
 * nothing: resting the thumb on the look area never sprints.
 *
 * The view gives it every touch of the look area and the time of each, asks
 * [pressed] when it sends the pad's state, and [nextChangeAt] when to send
 * the next: nothing else tells it that the click is over.
 */
class LookSprint {
    private var tapAt = NOT_YET
    private var tapX = 0f
    private var tapY = 0f
    private var pressedUntil = NOT_YET

    /**
     * A touch went down on the look area at ([x], [y]) at [millis]. True
     * when it is the second of a double tap, within [reach] pixels of the
     * first: sprint is pressed from now.
     */
    fun down(x: Float, y: Float, millis: Long, reach: Float): Boolean {
        val second = tapAt != NOT_YET && millis >= tapAt && millis - tapAt <= DOUBLE_TAP_MILLIS &&
            hypot(x - tapX, y - tapY) <= reach
        // Whatever it was, the tap before it is used up: a third touch starts over.
        tapAt = NOT_YET
        if (second) pressedUntil = millis + PRESS_MILLIS
        return second
    }

    /**
     * A touch of the look area came up at ([x], [y]) at [millis]. [tap]:
     * it was short and still (TouchLook.isTap). The caller leaves out the
     * touch that [down] answered true for: the second tap is not the first
     * of another pair.
     */
    fun up(x: Float, y: Float, millis: Long, tap: Boolean) {
        if (!tap) {
            tapAt = NOT_YET
            return
        }
        tapAt = millis
        tapX = x
        tapY = y
    }

    /** Sprint is pressed at [now]. */
    fun pressed(now: Long): Boolean = pressedUntil != NOT_YET && now < pressedUntil

    /** When sprint will be let go, or [NOT_YET] when it is not pressed. */
    fun nextChangeAt(now: Long): Long = if (pressed(now)) pressedUntil else NOT_YET

    /** Let go and forgotten: the pad is hidden, edited or paused. */
    fun cancel() {
        tapAt = NOT_YET
        pressedUntil = NOT_YET
    }

    companion object {
        /** From the first tap coming up to the second touch going down: Android's own double tap. */
        const val DOUBLE_TAP_MILLIS = 300L

        /** How far apart the two may be, in dp: Android's own, a little over a centimetre and a half. */
        const val DOUBLE_TAP_REACH_DP = 100f

        /** How long the click lasts: three frames of a title drawing 30 a second. */
        const val PRESS_MILLIS = 100L

        const val NOT_YET = Long.MAX_VALUE
    }
}
