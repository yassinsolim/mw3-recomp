package com.mw2.recomp

import android.view.MotionEvent
import kotlin.math.abs

/**
 * The reports a motion event stands for.
 *
 * Android does not deliver a pad's axis reports one by one: those that come
 * in between two frames of the app arrive as a single event, whose own
 * values are the newest report and whose history ([MotionEvent.getHistorySize])
 * is the older ones. A trigger pulled and let go inside one frame -- a tap,
 * 33 ms at 30 frames a second -- is in the history and nowhere else: the
 * event ends with the trigger at rest. Reading only the event's own values,
 * as GamepadInput did, never saw it, however the runtime held on to what it
 * was told (tap_latch.h). The same goes for the left trigger and for a D-pad
 * that is a hat (AXIS_HAT_X, AXIS_HAT_Y), the other axes that stand for a button.
 *
 * The samples are numbered from the oldest, 0, to the newest, `size - 1`.
 */
internal class MotionSamples(private val event: MotionEvent) {
    private val history = event.historySize

    /** The history and the event's own values. */
    val size: Int get() = history + 1

    /** [axis] at [sample]; the first pointer's, which is the only one a pad has. */
    fun value(axis: Int, sample: Int): Float =
        if (sample < history) event.getHistoricalAxisValue(axis, sample) else event.getAxisValue(axis)
}

/** What a pad reported at one sample of a motion event: sticks (the dead zone taken out), triggers (0 to 1) and hat. */
internal class PadReading(
    val lx: Float, val ly: Float, val rx: Float, val ry: Float,
    val lt: Float, val rt: Float, val hatX: Float, val hatY: Float,
) {
    /** Sticks centred, triggers let go, hat in the middle: a pad's first report on connecting. */
    val atRest: Boolean
        get() = lx == 0f && ly == 0f && rx == 0f && ry == 0f && lt <= 0.1f && rt <= 0.1f &&
            abs(hatX) <= 0.5f && abs(hatY) <= 0.5f
}

/** An axis's range as the device says it (`InputDevice.MotionRange`'s `min` and `max`). */
internal class AxisRange(val min: Float, val max: Float) {
    /**
     * [raw] as a fraction of the way from [min] to [max], 0 to 1: an axis that rests at the bottom of its range is
     * 0 there and 1 at the top. A range that says nothing leaves the value itself, kept within 0 to 1.
     */
    fun fraction(raw: Float): Float =
        if (max > min) ((raw - min) / (max - min)).coerceIn(0f, 1f) else raw.coerceIn(0f, 1f)
}

/** The two axes a pad may have its triggers on, the left trigger's first. */
internal enum class AxisPair(val left: Int, val right: Int) {
    /** Linux's numbering of the Xbox 360 compatible pads (the xpad driver): the right stick is on RX and RY. */
    ZRZ(MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ),

    /** The numbering of a PlayStation-style HID pad Android has no layout for: the right stick is on Z and RZ. */
    RXRY(MotionEvent.AXIS_RX, MotionEvent.AXIS_RY),
}

/**
 * Which two of a pad's Z, RZ, RX and RY are its triggers, learnt from how the axes behave. See [PadAxes] for why
 * the axes alone do not say.
 *
 * A trigger rests at the bottom of its range (-1 of -1 to 1), a stick in the middle. The reports are told in the
 * order they came, and a pair of axes is taken for the triggers when
 *  - both its axes were at the bottom of their ranges on [RESTED_FOR] reports in a row: a trigger pulled and let
 *    go reports it, a trigger never moved does not (Android's 0 of an axis that has not reported is the middle of
 *    a range of -1 to 1, not the bottom), and the two axes of a stick cannot both be at the bottom, as the
 *    gate of a stick is round; and
 *  - the other pair was not at the bottom on any of them, and
 *  - the pair has not been seen to rest in the middle.
 * A pair whose two axes have both reported and then stayed in the middle for [CENTRED_FOR] reports in a row is a
 * stick, now and for the rest of the pad's time: it is never taken for the triggers, and it is given back if it
 * had been (a stick held in a corner of a square gate would have looked like triggers at rest).
 *
 * No Android in here, so the rule is tested on its own (TriggerLearnerTest).
 */
internal class TriggerLearner(z: AxisRange, rz: AxisRange, rx: AxisRange, ry: AxisRange) {
    private val ranges = arrayOf(z, rz, rx, ry)
    private val heard = BooleanArray(4)
    private val place = FloatArray(4)
    private val atBottom = IntArray(2)
    private val atCentre = IntArray(2)
    private val isStick = BooleanArray(2)

    /** The pair the triggers are on, once the pad has shown which it is; null until then. */
    var pair: AxisPair? = null
        private set

    /** [raw], the value of one of the four axes, as 0 to 1 of that axis's own range. */
    fun fraction(axis: Int, raw: Float): Float {
        val at = AXES.indexOf(axis)
        return if (at < 0) 0f else ranges[at].fraction(raw)
    }

    /** What the four axes reported on one report; the reports are told oldest first. */
    fun observe(z: Float, rz: Float, rx: Float, ry: Float) {
        note(0, z)
        note(1, rz)
        note(2, rx)
        note(3, ry)
        for (p in 0..1) {
            val first = 2 * p
            val second = first + 1
            atBottom[p] = if (place[first] <= BOTTOM && place[second] <= BOTTOM) atBottom[p] + 1 else 0
            val inMiddle = heard[first] && heard[second] && place[first] in MIDDLE_FROM..MIDDLE_TO &&
                place[second] in MIDDLE_FROM..MIDDLE_TO
            atCentre[p] = if (inMiddle) atCentre[p] + 1 else 0
            if (atCentre[p] >= CENTRED_FOR) isStick[p] = true
        }
        val now = pair
        pair = when {
            now != null && !isStick[now.ordinal] -> now
            ready(AxisPair.ZRZ, AxisPair.RXRY) -> AxisPair.ZRZ
            ready(AxisPair.RXRY, AxisPair.ZRZ) -> AxisPair.RXRY
            else -> null
        }
    }

    private fun note(at: Int, raw: Float) {
        if (raw != 0f) heard[at] = true
        place[at] = ranges[at].fraction(raw)
    }

    private fun ready(candidate: AxisPair, other: AxisPair): Boolean =
        !isStick[candidate.ordinal] && atBottom[candidate.ordinal] >= RESTED_FOR && atBottom[other.ordinal] == 0

    companion object {
        private val AXES = intArrayOf(MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ, MotionEvent.AXIS_RX, MotionEvent.AXIS_RY)

        /** Reports in a row with both axes of a pair at the bottom of their ranges before the pair is the triggers. */
        const val RESTED_FOR = 3

        /** Reports in a row with both axes of a pair in the middle of their ranges before the pair is a stick. */
        const val CENTRED_FOR = 10

        /** The bottom of a range: the lowest twentieth, -0.9 and under of -1 to 1. */
        private const val BOTTOM = 0.05f

        /** The middle of a range: within a tenth of it, -0.2 to 0.2 of -1 to 1. */
        private const val MIDDLE_FROM = 0.4f
        private const val MIDDLE_TO = 0.6f
    }
}

/**
 * Which axes of one pad are its right stick and its triggers.
 *
 * Android names a pad's axes by the key layout of its model, and the layouts disagree about Z and RZ. A pad
 * whose layout has the triggers (LTRIGGER and RTRIGGER, or BRAKE and GAS: the Xbox and PlayStation pads, the
 * Odin's) has its right stick on Z and RZ, and is read so, as it always was.
 *
 * A pad Android has no layout for gets the generic one: Z, RZ, RX and RY and no named trigger. Two kinds of pad
 * share that axis set. The Xbox 360 compatible pads send their triggers on Z and RZ and the right stick on RX
 * and RY (Linux's xpad numbering); a PlayStation-style HID pad sends the right stick on Z and RZ and the triggers
 * on RX and RY. Which is which is in how the axes behave, not in which there are: a trigger rests at the bottom
 * of its range and a stick in the middle, and a trigger never moved is at neither, for Android reports 0 of an
 * axis until its first report and a trigger at rest sends none, so it reads as a half-pulled trigger. Taken for
 * triggers on the axes alone, the first kind of pad would have been right, and the second would have had its
 * right stick for triggers held half pulled for ever: fire and aim on, the view not turning. So such a pad is
 * read as it always was (the right stick on Z and RZ, no analogue trigger) until [TriggerLearner] has seen
 * which pair is the triggers.
 *
 * No Android in here beyond the axis numbers, so the rule is tested on its own (PadAxesTest).
 */
internal class PadAxes private constructor(
    /** The right stick unless the triggers turn out to be on Z and RZ: those where the pad has them, else RX and RY. */
    private val usualX: Int,
    private val usualY: Int,
    /** Only for a pad with Z, RZ, RX and RY and no named trigger, which the axes do not tell which pair is its triggers. */
    private val learner: TriggerLearner?,
) {
    /** The pair of axes the pad has been seen to have its triggers on; null while that is not known, and for a pad whose layout names them. */
    val triggersOn: AxisPair? get() = learner?.pair

    /** The axes of the right stick. */
    val rightX: Int get() = if (triggersOn == AxisPair.ZRZ) MotionEvent.AXIS_RX else usualX
    val rightY: Int get() = if (triggersOn == AxisPair.ZRZ) MotionEvent.AXIS_RY else usualY

    /** What the pad's Z, RZ, RX and RY report now. The reports are told oldest first: a pad that learns learns from them. */
    fun observe(z: Float, rz: Float, rx: Float, ry: Float) {
        learner?.observe(z, rz, rx, ry)
    }

    /** [raw], the value of an axis of [triggersOn], as a trigger's 0 to 1 of that axis's own range. */
    fun trigger(axis: Int, raw: Float): Float = learner?.fraction(axis, raw) ?: 0f

    companion object {
        /** The axes of a pad whose axes have the ranges [range] says, null for an axis it has not. */
        fun of(range: (Int) -> AxisRange?): PadAxes {
            val named = range(MotionEvent.AXIS_LTRIGGER) != null || range(MotionEvent.AXIS_RTRIGGER) != null ||
                range(MotionEvent.AXIS_BRAKE) != null || range(MotionEvent.AXIS_GAS) != null
            val z = range(MotionEvent.AXIS_Z)
            val rz = range(MotionEvent.AXIS_RZ)
            val rx = range(MotionEvent.AXIS_RX)
            val ry = range(MotionEvent.AXIS_RY)
            return PadAxes(
                if (z != null) MotionEvent.AXIS_Z else MotionEvent.AXIS_RX,
                if (rz != null) MotionEvent.AXIS_RZ else MotionEvent.AXIS_RY,
                if (!named && z != null && rz != null && rx != null && ry != null) TriggerLearner(z, rz, rx, ry) else null,
            )
        }

        /** The axes of the pad that sent [event]; those of a pad with only the usual axes where the event names no device. */
        fun of(event: MotionEvent): PadAxes {
            val device = event.device
            return of { axis -> device?.getMotionRange(axis, event.source)?.let { AxisRange(it.min, it.max) } }
        }
    }
}

/** The readings of a motion event, oldest first. */
internal object PadReadings {
    fun of(event: MotionEvent, axes: PadAxes = PadAxes.of(event)): List<PadReading> {
        val samples = MotionSamples(event)
        return List(samples.size) { reading(event, samples, axes, it) }
    }

    private fun reading(event: MotionEvent, samples: MotionSamples, axes: PadAxes, at: Int): PadReading {
        fun value(which: Int) = samples.value(which, at)
        // A pad that learns which of its axes are the triggers learns from each report before it is read, in the order they came.
        axes.observe(value(MotionEvent.AXIS_Z), value(MotionEvent.AXIS_RZ), value(MotionEvent.AXIS_RX), value(MotionEvent.AXIS_RY))
        val lx = stick(event, MotionEvent.AXIS_X, value(MotionEvent.AXIS_X))
        val ly = stick(event, MotionEvent.AXIS_Y, value(MotionEvent.AXIS_Y))
        val rx = stick(event, axes.rightX, value(axes.rightX))
        val ry = stick(event, axes.rightY, value(axes.rightY))
        val learnt = axes.triggersOn
        val lt: Float
        val rt: Float
        if (learnt != null) {
            lt = axes.trigger(learnt.left, value(learnt.left))
            rt = axes.trigger(learnt.right, value(learnt.right))
        } else {
            lt = value(MotionEvent.AXIS_LTRIGGER).takeIf { it > 0f } ?: value(MotionEvent.AXIS_BRAKE)
            rt = value(MotionEvent.AXIS_RTRIGGER).takeIf { it > 0f } ?: value(MotionEvent.AXIS_GAS)
        }
        // Some pads report the d-pad as a hat rather than as keys.
        return PadReading(lx, ly, rx, ry, lt, rt, value(MotionEvent.AXIS_HAT_X), value(MotionEvent.AXIS_HAT_Y))
    }

    /**
     * One axis, with the device's own flat zone taken out. A worn stick that
     * rests at 0.12 would otherwise walk the player into a wall; the device
     * knows how far it drifts and says so.
     */
    private fun stick(event: MotionEvent, which: Int, raw: Float): Float {
        val range = event.device?.getMotionRange(which, event.source)
        val flat = range?.flat ?: 0.05f
        val dead = maxOf(flat, 0.08f)
        if (abs(raw) <= dead) return 0f
        val sign = if (raw < 0) -1f else 1f
        return sign * ((abs(raw) - dead) / (1f - dead)).coerceIn(0f, 1f)
    }
}

/** What one call of `NativeBridge.nativePadState` carries besides the sticks: the buttons, and the triggers from 0 to 255. */
internal data class PadPush(val buttons: Int, val leftTrigger: Int, val rightTrigger: Int)

/**
 * What the runtime is told of the readings of one motion event.
 *
 * The runtime keeps a press that came and went between two of the title's
 * reads (tap_latch.h), but only one it was told of, so the buttons that are
 * axes -- the triggers and the hat -- are handed on reading by reading, oldest
 * first. A reading that says what the one before it did is not told again: a
 * held trigger, a stick on the move, a slow analogue pull that stays on one
 * side of the title's dead zone is told once, as before the history was read;
 * a tap is told as it was, pressed and then let go. The newest reading is
 * always told, and it is the one the sticks are taken from: their history is
 * not replayed, the newest report wins.
 *
 * No Android here, so the rule is tested on its own (PadReplayTest).
 */
internal object PadReplay {
    private const val DPAD = NativeBridge.UP or NativeBridge.DOWN or NativeBridge.LEFT or NativeBridge.RIGHT

    /**
     * The calls to make for [readings] (oldest first), given the pad's [buttons]
     * as they were and its [triggers], which end as the newest reading has them:
     * one for each reading that changes a button or a trigger, and one for the
     * newest whatever it changes. So one call when only a stick moved, and
     * never more than there are readings.
     */
    fun pushes(readings: List<PadReading>, triggers: PadTriggers, buttons: Int): List<PadPush> {
        val calls = ArrayList<PadPush>(2)
        var told = PadPush(buttons, triggers.value(PadTriggers.LEFT), triggers.value(PadTriggers.RIGHT))
        for ((at, read) in readings.withIndex()) {
            triggers.axis(PadTriggers.LEFT, read.lt)
            triggers.axis(PadTriggers.RIGHT, read.rt)
            var bits = told.buttons and DPAD.inv()
            if (read.hatX < -0.5f) bits = bits or NativeBridge.LEFT
            if (read.hatX > 0.5f) bits = bits or NativeBridge.RIGHT
            if (read.hatY < -0.5f) bits = bits or NativeBridge.UP
            if (read.hatY > 0.5f) bits = bits or NativeBridge.DOWN
            val now = PadPush(bits, triggers.value(PadTriggers.LEFT), triggers.value(PadTriggers.RIGHT))
            if (now != told || at == readings.lastIndex) calls.add(now)
            told = now
        }
        return calls
    }
}
