package com.mw2.recomp

import java.util.Locale

/**
 * Which player each physical controller is. No Android in here, so the rules
 * are tested on their own (PadSlotsTest); GamepadInput feeds it.
 *
 * Slot 0 is the first controller, the one the title always has signed in, and
 * the touch controls are always there. A built-in pad (the Thor's, the
 * Flip's) is that player, however many input devices it shows up as, and so
 * is the first other pad pressed: one person holding one pad must never be the
 * second controller, which the title treats as a player nobody signed in and
 * will not save for. Only a second pad is slot 1, a third slot 2.
 *
 * A slot is given on a pad's first press, never when a device is enumerated:
 * a phone lists devices that have pad bits and are not pads, and one of them
 * listed first used to take slot 0. A Bluetooth pad that sleeps and wakes
 * comes back under a new device id; its descriptor (Android's id for the
 * physical device, the same across reconnects) gets it the slot it had.
 */
class PadSlots {

    /** One input device: Android's id for this connection, its descriptor, its name. */
    data class Device(val id: Int, val descriptor: String, val name: String, val builtIn: Boolean)

    /** A device that went, the slot it had, and whether nothing holds that slot now. */
    data class Gone(val device: Device, val slot: Int, val slotEmpty: Boolean)

    private class Held(val device: Device, val slot: Int)

    private val live = LinkedHashMap<Int, Held>()
    /** The slot each pad's descriptor last had, other than a built-in one's. */
    private val remembered = HashMap<String, Int>()

    fun slotOf(id: Int): Int? = live[id]?.slot

    fun deviceOf(id: Int): Device? = live[id]?.device

    fun isEmpty(): Boolean = live.isEmpty()

    fun occupied(slot: Int): Boolean = live.values.any { it.slot == slot }

    /**
     * The slot for a pad on its press, given one if it has none. The second
     * of the pair says the slot had nobody before (the runtime is told a
     * controller came). Null when four other pads hold the four slots.
     */
    fun take(device: Device): Pair<Int, Boolean>? {
        live[device.id]?.let { return it.slot to false }
        val slot = if (device.builtIn) 0 else {
            fun heldByPad(slot: Int) = live.values.any { !it.device.builtIn && it.slot == slot }
            remembered[device.descriptor]?.takeIf { !heldByPad(it) }
                ?: (0 until SLOTS).firstOrNull { !heldByPad(it) }
                ?: return null
        }
        val wasEmpty = !occupied(slot)
        live[device.id] = Held(device, slot)
        if (!device.builtIn) remembered[device.descriptor] = slot
        return slot to wasEmpty
    }

    /** The device with this id is gone; null when it had no slot. */
    fun remove(id: Int): Gone? {
        val held = live.remove(id) ?: return null
        return Gone(held.device, held.slot, !occupied(held.slot))
    }

    /** Everything whose id is not among the devices there now goes. */
    fun keepOnly(present: Set<Int>): List<Gone> =
        live.keys.filter { it !in present }.mapNotNull { remove(it) }

    companion object {
        const val SLOTS = 4

        /**
         * A controller, not a keyboard, mouse or stylus: a real device with
         * the gamepad or joystick source and an A button or a stick. Android
         * sets the gamepad source on keyboards that merely have gamepad keys.
         */
        fun isPad(virtual: Boolean, sources: Int, hasButtonA: Boolean, hasStick: Boolean): Boolean =
            whyNotPad(virtual, sources, hasButtonA, hasStick) == null

        /** Why [isPad] turns a device down, in a report's words; null for a controller. */
        fun whyNotPad(virtual: Boolean, sources: Int, hasButtonA: Boolean, hasStick: Boolean): String? = when {
            virtual -> "a virtual device"
            !has(sources, SOURCE_JOYSTICK) && !has(sources, SOURCE_GAMEPAD) -> "Android reports no gamepad or joystick"
            !hasButtonA && !hasStick -> "no A button and no stick"
            else -> null
        }

        /**
         * Whether a report names a device: everything Android calls external
         * and whatever has a pad's bits. The phone's own screen, keys and
         * sensors are left out unless Android calls one of them a pad.
         */
        fun reported(external: Boolean, sources: Int): Boolean =
            external || has(sources, SOURCE_JOYSTICK) || has(sources, SOURCE_GAMEPAD)

        /**
         * One device in a shared report: what Android says it is and whether
         * the game takes its buttons. A player whose controller "does
         * nothing" has the app's switch off or a device that Android does
         * not report as a pad (a touch-mapping or keyboard mode); without
         * this line a log cannot tell which. A pad whose buttons arrive and
         * whose sticks do not (C0612) is a third case: the joystick axes
         * Android lists for it are named, since the game reads the left
         * stick from X and Y and the right from Z and RZ, or RX and RY
         * (PadReadings). "external" is Android's word, not a fact about the
         * hardware: a handheld's own pad can be external to it (the Retroid
         * Pocket Flip 2's is). The name is given only for a device with
         * the gamepad or joystick source: a keyboard's, a mouse's or a
         * headset's name can be its owner's, and a report is shared in
         * public; the vendor and product id say what such a device is.
         */
        fun reportLine(
            name: String, vendorId: Int, productId: Int, external: Boolean,
            virtual: Boolean, sources: Int, hasButtonA: Boolean, joystickAxes: List<String>,
        ): String {
            val kinds = SOURCE_NAMES.filter { has(sources, it.first) }.joinToString("+") { it.second }.ifEmpty { "none" }
            val verdict = whyNotPad(virtual, sources, hasButtonA, "X" in joystickAxes)?.let { "not taken as a controller ($it)" }
                ?: "taken as a controller"
            val axes = when {
                !has(sources, SOURCE_JOYSTICK) && !has(sources, SOURCE_GAMEPAD) -> ""
                joystickAxes.isEmpty() -> ", no joystick axes"
                else -> ", joystick axes " + joystickAxes.joinToString(" ")
            }
            val pad = has(sources, SOURCE_JOYSTICK) || has(sources, SOURCE_GAMEPAD)
            // A name is the device's own text: nothing in it may break the line.
            val shown = name.map { if (it.isISOControl() || it == '"') ' ' else it }.joinToString("").trim().take(NAME_LENGTH)
            return String.format(
                Locale.US, "%s%04x:%04x %s, sources %s (0x%x): %s%s",
                if (pad) "\"$shown\" " else "", vendorId, productId, if (external) "external" else "internal", kinds, sources, verdict, axes,
            )
        }

        /**
         * The accessibility services in a shared report. The player of
         * C0612 reported that his controller did nothing in the game until
         * he dealt with an accessibility setting on his phone. A service can
         * ask Android for every key press before the app gets it and, from
         * Android 14, for the motion events of the sources it names, a
         * pad's sticks among them: what a service takes of those the app
         * never sees. Touch exploration moves a highlight of its own over
         * the views. Only a service that asks for such input is named
         * ([accessibilityAsks]): which other services a player has switched
         * on is no business of a log that is shared in public, so those
         * are counted.
         */
        fun accessibilityLine(asking: List<String>, others: Int, touchExploration: Boolean): String {
            val on = asking.size + others
            val services = when {
                on == 0 -> "no accessibility service is on"
                asking.isEmpty() -> "$on on, none asks for key presses or motion events"
                else -> "$on on, asking for input before the app: " + asking.joinToString(", ")
            }
            return if (touchExploration) "$services; touch exploration is on" else services
        }

        /** One service's part of [accessibilityLine]; null for a service that asks for no input. */
        fun accessibilityAsks(id: String, keys: Boolean, motionSources: Int): String? {
            val asks = listOfNotNull(
                if (keys) "key presses" else null,
                if (motionSources != 0) String.format(Locale.US, "motion events of sources 0x%x", motionSources) else null,
            )
            return if (asks.isEmpty()) null else "$id (${asks.joinToString(", ")})"
        }

        private fun has(sources: Int, source: Int) = sources and source == source

        // InputDevice's values, here so the tests need no Android.
        const val SOURCE_GAMEPAD = 0x00000401
        const val SOURCE_JOYSTICK = 0x01000010
        /** How much of a pad's name a report shows. */
        private const val NAME_LENGTH = 48
        private val SOURCE_NAMES = listOf(
            SOURCE_GAMEPAD to "gamepad", SOURCE_JOYSTICK to "joystick", 0x00000201 to "dpad",
            0x00000101 to "keyboard", 0x00001002 to "touchscreen", 0x00002002 to "mouse",
            0x00100008 to "touchpad", 0x00004002 to "stylus",
        )
    }
}
