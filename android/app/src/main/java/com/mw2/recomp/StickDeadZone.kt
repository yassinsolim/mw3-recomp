package com.mw2.recomp

import kotlin.math.abs
import kotlin.math.hypot
import kotlin.math.min

/**
 * How much of a physical controller's stick around its centre is nothing
 * (Prefs.padDeadZone), and what becomes of the rest.
 *
 * [AUTOMATIC], what every player has who chose nothing, is the app's since
 * its first Android build: each axis by itself, without the flat zone the
 * device says it has or 8%, whichever is more. A stick that has worn past
 * what its device says drifts through that, and it is square: a push nearly
 * straight up loses what little it has to the side.
 *
 * A number, 0 to [MAX] percent, is the player's own, for the stick as a
 * whole: within that distance of the centre it rests, and from there to the
 * edge it goes from nothing to full, so no step is felt at the zone's edge,
 * the direction is the thumb's and a full push is still one.
 *
 * The titles take a dead zone of their own off what they are handed (a
 * fifth of the stick for a look, in Modern Warfare 3), which this is before
 * and cannot take away.
 */
internal object StickDeadZone {
    const val AUTOMATIC = -1
    const val MAX = 35

    /** One axis, without the device's own [flat] zone. */
    fun automatic(raw: Float, flat: Float): Float {
        val dead = maxOf(flat, 0.08f)
        if (abs(raw) <= dead) return 0f
        val sign = if (raw < 0) -1f else 1f
        return sign * ((abs(raw) - dead) / (1f - dead)).coerceIn(0f, 1f)
    }

    /** What both axes of a stick at ([x], [y]) are multiplied by, for a dead zone of [percent]. */
    fun scale(x: Float, y: Float, percent: Int): Float {
        val dead = percent.coerceIn(0, MAX) / 100f
        val length = hypot(x, y)
        if (length <= dead) return 0f
        return (min(length, 1f) - dead) / (1f - dead) / length
    }
}
