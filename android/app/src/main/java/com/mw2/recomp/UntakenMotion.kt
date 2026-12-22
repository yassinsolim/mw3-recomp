package com.mw2.recomp

/**
 * A stick's or a hat's motion that the game did not take as a controller's
 * (GamepadInput.onMotion said no). No Android in here, so the rules are
 * tested on their own (UntakenMotionTest).
 *
 * Android makes D-pad keys of a joystick motion nobody handled, and those
 * keys move the key focus: with Physical controllers off, or from a device
 * that is not a controller, a stick pushed in the game put the focus on the
 * Menu button, and a press then opened the menu. So in the game such a
 * motion stops at the game's screen. Where a pad is meant to drive the
 * screen (the app's menu, the first run's help, the control editor) and
 * before the game has started, it goes on to Android as it always did.
 */
object UntakenMotion {

    /** Why GamepadInput turns a motion down, in a log's words. */
    enum class Why(val words: String) {
        PADS_OFF("Physical controllers is off"),
        NO_JOYSTICK_SOURCE("its source has no joystick bit"),
        NOT_A_MOVE("it is not a move"),
        NO_SLOT("its device gets no slot"),
    }

    /**
     * Why a motion is turned down before its device is looked at; null when
     * it is read (its device may still get no slot: [Why.NO_SLOT]).
     */
    fun why(padsOn: Boolean, source: Int, action: Int): Why? = when {
        !padsOn -> Why.PADS_OFF
        !has(source, PadSlots.SOURCE_JOYSTICK) -> Why.NO_JOYSTICK_SOURCE
        action != ACTION_MOVE -> Why.NOT_A_MOVE
        else -> null
    }

    /** A motion with the joystick or the gamepad source: the kind Android makes D-pad keys of, or a pad's own. */
    fun fromPad(source: Int): Boolean = has(source, PadSlots.SOURCE_JOYSTICK) || has(source, PadSlots.SOURCE_GAMEPAD)

    /**
     * Whether a motion the game did not take stops at the game's screen
     * instead of going on to Android: in the game only, and only a pad's.
     * A mouse's or a touchpad's motion goes on as before.
     */
    fun dropped(started: Boolean, editing: Boolean, menuOpen: Boolean, helpOpen: Boolean, source: Int): Boolean =
        started && !editing && !menuOpen && !helpOpen && fromPad(source)

    /**
     * Said once for a device id, and again only when the reason is another
     * one (the switch was turned, the device became a pad): a stick sends
     * hundreds of reports a second.
     */
    class Told {
        private val last = HashMap<Int, Why>()

        /** True when this reason has not been said for this device yet. */
        fun firstTime(deviceId: Int, why: Why): Boolean = last.put(deviceId, why) != why

        /** The device went: another one under its id is told of afresh. */
        fun forget(deviceId: Int) {
            last.remove(deviceId)
        }
    }

    /** The log's line. [detail] says more than the reason's own words where there is more to say (which kind of device got no slot). */
    fun logLine(name: String?, deviceId: Int, source: Int, why: Why, detail: String? = null): String =
        "pad: a stick or hat motion from \"${name ?: "?"}\" id $deviceId (source 0x${Integer.toHexString(source)}) " +
            "is not the game's: ${why.words}${if (detail == null) "" else " ($detail)"}. " +
            "With no menu, help page or editor open it stops here; Android gets no D-pad keys of it to move the focus with"

    private fun has(sources: Int, source: Int) = sources and source == source

    /** MotionEvent.ACTION_MOVE. */
    private const val ACTION_MOVE = 2
}
