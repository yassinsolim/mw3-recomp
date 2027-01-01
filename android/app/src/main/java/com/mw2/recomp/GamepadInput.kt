package com.mw2.recomp

import android.content.Context
import android.hardware.input.InputManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent

/**
 * A physical controller, turned into the same state the touch pad produces.
 *
 * Android reports pads through two channels -- keys for the buttons, motion
 * events for the sticks and triggers -- and a device can appear on either
 * before the other. Both are funnelled here so the runtime sees one pad per
 * player, whichever way its parts arrived.
 *
 * The whole thing can be switched off (Prefs.gamepadEnabled). That is not a
 * nicety: plenty of phones enumerate something as a gamepad that is not one,
 * and a stick reading half-left that nobody is touching makes the game
 * unplayable in a way nothing else explains.
 */
class GamepadInput {

    private var enabled = true

    /** Which player each controller is (PadSlots.kt). */
    private val slots = PadSlots()
    private val held = Array(4) { PadHeld() }

    /** Which axes are the right stick and the triggers of each pad: asked of the device once, then what its reports show (PadAxes); dropped with the pad. */
    private val padAxes = HashMap<Int, PadAxes>()

    /** The devices whose motion was turned down, and why: logged once each (UntakenMotion.Told). */
    private val untakenTold = UntakenMotion.Told()

    private var inputManager: InputManager? = null

    /**
     * Devices coming and going while the game runs. A Bluetooth pad that
     * sleeps comes back under a new id; without this its old id kept slot 0
     * and the pad became the second controller until the app was put away
     * and brought back.
     */
    private val deviceListener = object : InputManager.InputDeviceListener {
        override fun onInputDeviceAdded(deviceId: Int) {
            val device = InputDevice.getDevice(deviceId) ?: return
            if (isPad(device)) log("pad: \"${device.name}\" id $deviceId connected; it gets a slot on its first press")
        }

        override fun onInputDeviceRemoved(deviceId: Int) = drop(deviceId)

        override fun onInputDeviceChanged(deviceId: Int) {
            // A device that is no longer a pad, or that is another device
            // under the same id, starts over.
            val had = slots.deviceOf(deviceId) ?: return
            val device = InputDevice.getDevice(deviceId)
            if (device == null || !isPad(device) || device.descriptor != had.descriptor) drop(deviceId)
        }
    }

    /** Listens for devices from now until [stopListening]. */
    fun listen(context: Context) {
        if (inputManager != null) return
        val manager = context.getSystemService(InputManager::class.java) ?: return
        manager.registerInputDeviceListener(deviceListener, Handler(Looper.getMainLooper()))
        inputManager = manager
    }

    fun stopListening() {
        inputManager?.unregisterInputDeviceListener(deviceListener)
        inputManager = null
    }

    /** A controller's right stick, left and right turned round: the titles' own Invert option is for up and down only. */
    @Volatile
    var invertRightX = false

    /** The player's dead zone for both sticks, a percentage or [StickDeadZone.AUTOMATIC]. */
    @Volatile
    var deadZone = StickDeadZone.AUTOMATIC

    /** Swap bumpers (L1/R1) with triggers (L2/R2) so bumpers aim and fire ([PadLayout]). */
    @Volatile
    var flipTriggers = false

    /** Tactical layout: swap B (crouch/prone) with R3 (melee) ([PadLayout]). */
    @Volatile
    var tacticalLayout = false

    /** Player 1's controller sent a press or a stick off its centre, by its device id; on the main thread, as the next. */
    var onUsed: (deviceId: Int) -> Unit = {}

    /** A controller that had a slot is not there any more. */
    var onGone: (deviceId: Int) -> Unit = {}

    fun setEnabled(value: Boolean) {
        if (enabled == value) return
        enabled = value
        NativeBridge.nativePadEnabled(value)
        if (!value) release() else refreshDevices()
    }

    /**
     * Everything let go, or whatever was held stays held forever: the pads
     * are being ignored from now on, or their events go to the app's menu
     * and the game does not see the buttons come up. A stick held as the
     * menu opens is let go with the rest and not given back as it closes:
     * the game goes on under the menu and would walk on, and the menu takes
     * the pad's motion, so nothing says where the stick is at close, or
     * that the thumb is still on it; its next report sets it.
     */
    fun release() {
        for (slot in 0 until 4) {
            held[slot].releaseAll()
            push(slot)
        }
    }

    /**
     * The buttons let go, the D-pad, the sticks and the triggers kept: the
     * swap of A with B and X with Y changed, and a button held under its old
     * name would stay held; a stick or a hat held through it is where it was,
     * and Android says nothing more of it until it moves.
     */
    fun releaseButtons() {
        for (slot in 0 until 4) {
            held[slot].releaseButtons()
            push(slot)
        }
    }

    /** Lets go of buttons and triggers when the controller layout changes mid-game; keeps sticks and D-pad. */
    fun releaseLayout() {
        for (slot in 0 until 4) {
            held[slot].releaseButtons()
            held[slot].triggers.release()
            push(slot)
        }
    }

    fun isEnabled(): Boolean = enabled

    /**
     * Forgets the devices that are not there any more: at start-up, and on
     * coming back to the front, in case a removal was missed meanwhile.
     */
    fun refreshDevices() {
        val present = InputDevice.getDeviceIds().toHashSet()
        for (gone in slots.keepOnly(present)) gone(gone)
    }

    fun hasAnyPad(): Boolean = !slots.isEmpty()

    private fun drop(deviceId: Int) {
        padAxes.remove(deviceId)
        untakenTold.forget(deviceId)
        gone(slots.remove(deviceId) ?: return)
    }

    private fun gone(gone: PadSlots.Gone) {
        padAxes.remove(gone.device.id)
        log("pad: \"${gone.device.name}\" id ${gone.device.id} gone from slot ${gone.slot}")
        onGone(gone.device.id)
        if (!gone.slotEmpty) return
        val slot = gone.slot
        held[slot].releaseAll()
        push(slot)
        NativeBridge.nativePadConnected(slot, false)
    }

    private fun isPad(device: InputDevice): Boolean = PadSlots.isPad(
        device.isVirtual, device.sources,
        device.hasKeys(KeyEvent.KEYCODE_BUTTON_A)[0],
        device.getMotionRange(MotionEvent.AXIS_X, InputDevice.SOURCE_JOYSTICK) != null,
    )

    /** The slot of the pad that sent an event, given on its first; null for a device that is not a pad. */
    private fun slotFor(deviceId: Int): Int? {
        slots.slotOf(deviceId)?.let { return it }
        val device = InputDevice.getDevice(deviceId) ?: return null
        if (!isPad(device)) return null
        // An id seen for the first time: whatever left meanwhile goes first,
        // so a pad back under a new id finds its old slot free.
        refreshDevices()
        // Before Android 10 there is no telling; such a pad is taken for an external one.
        val builtIn = Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q && !device.isExternal
        val entry = PadSlots.Device(deviceId, device.descriptor ?: "id $deviceId", device.name ?: "?", builtIn)
        val (slot, wasEmpty) = slots.take(entry) ?: return null
        log("pad: \"${entry.name}\" id $deviceId vendor ${hex(device.vendorId)}:${hex(device.productId)} " +
            "${if (builtIn) "built-in" else "external"}: slot $slot (player ${slot + 1})")
        if (wasEmpty) NativeBridge.nativePadConnected(slot, true)
        return slot
    }

    private fun hex(value: Int) = "%04x".format(value)

    private fun log(line: String) {
        android.util.Log.i("MW2", line)
        NativeBridge.nativeLog(false, line)
    }

    /** True when the event was a pad's and has been dealt with. */
    fun onKey(event: KeyEvent): Boolean {
        if (!enabled) return false
        val source = event.source
        val fromPad = source and InputDevice.SOURCE_GAMEPAD == InputDevice.SOURCE_GAMEPAD ||
            source and InputDevice.SOURCE_JOYSTICK == InputDevice.SOURCE_JOYSTICK
        if (!fromPad) return false
        // L2 and R2 as keys: a pad with switches for triggers sends no axis (PadTriggers).
        PadTriggers.sideOf(event.keyCode)?.let { side ->
            val slot = slotFor(event.deviceId) ?: return false
            when (event.action) {
                KeyEvent.ACTION_DOWN -> held[slot].triggers.key(side, true)
                KeyEvent.ACTION_UP -> held[slot].triggers.key(side, false)
                else -> return false
            }
            if (slot == 0 && event.action == KeyEvent.ACTION_DOWN) onUsed(event.deviceId)
            push(slot)
            return true
        }
        val bit = PadButtons.bitFor(event.keyCode)
        if (bit == 0) return false
        val slot = slotFor(event.deviceId) ?: return false
        when (event.action) {
            KeyEvent.ACTION_DOWN -> held[slot].buttons = held[slot].buttons or bit
            KeyEvent.ACTION_UP -> held[slot].buttons = held[slot].buttons and bit.inv()
            else -> return false
        }
        if (slot == 0 && event.action == KeyEvent.ACTION_DOWN) onUsed(event.deviceId)
        push(slot)
        return true
    }

    fun onMotion(event: MotionEvent): Boolean {
        UntakenMotion.why(enabled, event.source, event.action)?.let { return untaken(event, it) }
        // Android hands over what a pad reported between two frames as one event: the newest report is the
        // event's own values, the older ones are its history. A trigger pulled and let go inside one frame
        // (a tap) is in the history and nowhere else, so every report is read, oldest first, and what is a
        // button (the triggers, the hat) is passed on as it was: the runtime's tap latch can only keep a
        // pull it was told of (PadReplay).
        val layout = axesOf(event)
        val triggersWere = layout.triggersOn
        val readings = PadReadings.of(event, layout, deadZone)
        val learnt = layout.triggersOn
        if (learnt != null && learnt != triggersWere) logTriggers(event, learnt)

        // A device with no slot gets one for a press, not for a stick at
        // rest: a pad's first report on connecting is its sticks centred.
        if (readings.all { it.atRest } && slots.slotOf(event.deviceId) == null) return true
        val slot = slotFor(event.deviceId) ?: return untaken(event, UntakenMotion.Why.NO_SLOT)

        // The sticks are the newest report's.
        val newest = readings.last()
        val sticks = held[slot].axes
        sticks[0] = newest.lx
        // The guest's sticks point up; Android's point down.
        sticks[1] = -newest.ly
        sticks[2] = LookInvert.stickX(newest.rx, invertRightX)
        sticks[3] = -newest.ry

        if (slot == 0 && readings.any { !it.atRest }) onUsed(event.deviceId)
        for (state in PadReplay.pushes(readings, held[slot].triggers, held[slot].buttons)) {
            held[slot].buttons = state.buttons
            push(slot, state)
        }
        return true
    }

    /**
     * A motion that is not a controller's for the game: false, as onMotion
     * says of it, and one line in the log for a pad's (a mouse's motion is
     * not this class's business), so that a log shows why a stick did
     * nothing. What becomes of it is the screen's to say (UntakenMotion.dropped).
     */
    private fun untaken(event: MotionEvent, why: UntakenMotion.Why): Boolean {
        if (!UntakenMotion.fromPad(event.source) || !untakenTold.firstTime(event.deviceId, why)) return false
        val device = event.device
        // Which kind of device gets no slot: asked once, here, not for every report.
        val detail = if (why != UntakenMotion.Why.NO_SLOT) null else when {
            device == null -> "Android names no device for it"
            else -> PadSlots.whyNotPad(
                device.isVirtual, device.sources,
                device.hasKeys(KeyEvent.KEYCODE_BUTTON_A)[0],
                device.getMotionRange(MotionEvent.AXIS_X, InputDevice.SOURCE_JOYSTICK) != null,
            ) ?: "four other controllers hold the four slots"
        }
        log(UntakenMotion.logLine(device?.name, event.deviceId, event.source, why, detail))
        return false
    }

    private fun axesOf(event: MotionEvent): PadAxes {
        padAxes[event.deviceId]?.let { return it }
        val axes = PadAxes.of(event)
        // Not kept for an event that names no device: the answer is the usual axes, not what the pad has.
        if (event.device != null) padAxes[event.deviceId] = axes
        return axes
    }

    /** A pad with Z, RZ, RX and RY and no named trigger has shown which pair its triggers are on. */
    private fun logTriggers(event: MotionEvent, on: AxisPair) {
        log(
            "pad: \"${event.device?.name ?: "?"}\" id ${event.deviceId}: " + when (on) {
                AxisPair.ZRZ -> "its triggers rest on Z and RZ, its right stick is RX and RY"
                AxisPair.RXRY -> "its triggers rest on RX and RY, its right stick is Z and RZ"
            },
        )
    }

    private fun push(
        slot: Int,
        state: PadPush = PadPush(
            held[slot].buttons, held[slot].triggers.value(PadTriggers.LEFT), held[slot].triggers.value(PadTriggers.RIGHT),
        ),
    ) {
        val mapped = PadLayout.apply(state, flipTriggers, tacticalLayout)
        val sticks = held[slot].axes
        NativeBridge.nativePadState(
            slot, mapped.buttons, mapped.leftTrigger, mapped.rightTrigger,
            sticks[0], sticks[1], sticks[2], sticks[3],
        )
    }
}
