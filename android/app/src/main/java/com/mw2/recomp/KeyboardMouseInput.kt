package com.mw2.recomp

import android.os.Build
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import kotlin.math.sqrt

/**
 * Pure state machine for hardware Bluetooth/USB keyboard and mouse input on
 * Android (Q05: #424, #445, #446, #475).
 *
 * Feeds the runtime's existing touch-pad input channel (`nativeTouchState`) and
 * raw angle look channel (`nativeLookDelta`) only while a hardware keyboard or
 * mouse is actively pressed, so touch-screen and gamepad users never see extra
 * writes or interference.
 */
class KeyboardMouseState {
    data class Snapshot(
        val buttons: Int,
        val leftTrigger: Int,
        val rightTrigger: Int,
        val leftX: Float,
        val leftY: Float,
    )

    private var moveUp = false
    private var moveDown = false
    private var moveLeft = false
    private var moveRight = false
    private var keyButtons = 0
    private var mouseButtons = 0
    private var mouseLeft = false
    private var mouseRight = false

    /** True once a hardware keyboard/mouse has pressed something since the last [releaseAll]. */
    var active: Boolean = false
        private set

    fun onKey(keyCode: Int, down: Boolean): Boolean {
        when (keyCode) {
            KeyEvent.KEYCODE_W -> moveUp = down
            KeyEvent.KEYCODE_S -> moveDown = down
            KeyEvent.KEYCODE_A -> moveLeft = down
            KeyEvent.KEYCODE_D -> moveRight = down
            else -> {
                val bit = keyBit(keyCode)
                if (bit == 0) return false
                keyButtons = if (down) keyButtons or bit else keyButtons and bit.inv()
            }
        }
        if (down) active = true
        return true
    }

    /** Updates mouse trigger and button state from Android's `MotionEvent.buttonState` mask. */
    fun onMouseButtons(buttonState: Int): Boolean {
        val left = (buttonState and MotionEvent.BUTTON_PRIMARY) != 0
        val right = (buttonState and MotionEvent.BUTTON_SECONDARY) != 0
        var bits = 0
        if ((buttonState and MotionEvent.BUTTON_TERTIARY) != 0) bits = bits or NativeBridge.R3
        if ((buttonState and MotionEvent.BUTTON_BACK) != 0) bits = bits or NativeBridge.LB
        if ((buttonState and MotionEvent.BUTTON_FORWARD) != 0) bits = bits or NativeBridge.RB

        val changed = left != mouseLeft || right != mouseRight || bits != mouseButtons
        mouseLeft = left
        mouseRight = right
        mouseButtons = bits
        if (left || right || bits != 0) active = true
        return changed
    }

    fun snapshot(extraButtons: Int = 0): Snapshot {
        var lx = (if (moveRight) 1f else 0f) - (if (moveLeft) 1f else 0f)
        var ly = (if (moveUp) 1f else 0f) - (if (moveDown) 1f else 0f)
        if (lx != 0f && ly != 0f) {
            val inv = 1f / sqrt(2f)
            lx *= inv
            ly *= inv
        }
        return Snapshot(
            buttons = keyButtons or mouseButtons or extraButtons,
            leftTrigger = if (mouseRight) TRIGGER_FULL else 0,
            rightTrigger = if (mouseLeft) TRIGGER_FULL else 0,
            leftX = lx,
            leftY = ly,
        )
    }

    /** Clears every held key and mouse button; returns true if the runtime needs a zeroed state push. */
    fun releaseAll(): Boolean {
        val wasActive = active
        moveUp = false
        moveDown = false
        moveLeft = false
        moveRight = false
        keyButtons = 0
        mouseButtons = 0
        mouseLeft = false
        mouseRight = false
        active = false
        return wasActive
    }

    companion object {
        const val TRIGGER_FULL = 255

        /** True for a physical keyboard (rejects virtual keyboards and gamepads/joysticks). */
        fun isHardwareKeyboard(source: Int, isVirtual: Boolean): Boolean {
            if (isVirtual) return false
            if ((source and InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD) return false
            if ((source and InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) return false
            return (source and InputDevice.SOURCE_KEYBOARD) == InputDevice.SOURCE_KEYBOARD
        }

        /** True for a physical or pointer-captured mouse event. */
        fun isMouseSource(source: Int): Boolean =
            (source and InputDevice.SOURCE_MOUSE) == InputDevice.SOURCE_MOUSE ||
                (source and InputDevice.SOURCE_MOUSE_RELATIVE) == InputDevice.SOURCE_MOUSE_RELATIVE

        fun keyBit(keyCode: Int): Int = when (keyCode) {
            KeyEvent.KEYCODE_SPACE -> NativeBridge.A
            KeyEvent.KEYCODE_C, KeyEvent.KEYCODE_CTRL_LEFT, KeyEvent.KEYCODE_CTRL_RIGHT -> NativeBridge.B
            KeyEvent.KEYCODE_SHIFT_LEFT, KeyEvent.KEYCODE_SHIFT_RIGHT -> NativeBridge.L3
            KeyEvent.KEYCODE_R, KeyEvent.KEYCODE_F -> NativeBridge.X
            KeyEvent.KEYCODE_E, KeyEvent.KEYCODE_V -> NativeBridge.R3
            KeyEvent.KEYCODE_Q -> NativeBridge.LB
            KeyEvent.KEYCODE_G -> NativeBridge.RB
            KeyEvent.KEYCODE_1, KeyEvent.KEYCODE_2 -> NativeBridge.Y
            KeyEvent.KEYCODE_TAB -> NativeBridge.BACK
            KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER -> NativeBridge.START
            KeyEvent.KEYCODE_DPAD_UP -> NativeBridge.UP
            KeyEvent.KEYCODE_DPAD_DOWN -> NativeBridge.DOWN
            KeyEvent.KEYCODE_DPAD_LEFT -> NativeBridge.LEFT
            KeyEvent.KEYCODE_DPAD_RIGHT -> NativeBridge.RIGHT
            else -> 0
        }
    }
}

/**
 * Android event adapter around [KeyboardMouseState]: wires hardware keyboards
 * and Android 8+ Pointer Capture mice to `NativeBridge.nativeTouchState` and
 * `NativeBridge.nativeLookDelta`.
 */
class KeyboardMouseInput {
    private val state = KeyboardMouseState()

    @Volatile
    var enabled: Boolean = true

    @Volatile
    var lookInvert: LookInvert = LookInvert(horizontal = false, vertical = false)

    /** Invoked when Escape is pressed while playing (releases capture and opens the pause menu). */
    var onEscape: () -> Unit = {}

    private var captureTarget: View? = null

    fun attach(view: View) {
        captureTarget = view
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            view.isFocusable = true
            view.isFocusableInTouchMode = true
            view.setOnCapturedPointerListener { _, event -> onCapturedPointer(event) }
        }
    }

    fun requestCapture() {
        if (!enabled || Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return
        val v = captureTarget ?: return
        if (!v.hasPointerCapture()) {
            v.requestFocus()
            v.requestPointerCapture()
        }
    }

    fun releaseCapture() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return
        val v = captureTarget ?: return
        if (v.hasPointerCapture()) v.releasePointerCapture()
    }

    fun release() {
        releaseCapture()
        if (state.releaseAll()) {
            NativeBridge.nativeTouchState(0, 0, 0, 0f, 0f, 0f, 0f)
        }
    }

    fun onKey(event: KeyEvent): Boolean {
        if (!enabled) return false
        val isVirtual = event.device?.isVirtual ?: false
        if (!KeyboardMouseState.isHardwareKeyboard(event.source, isVirtual)) return false
        if (event.keyCode == KeyEvent.KEYCODE_ESCAPE) {
            if (event.action == KeyEvent.ACTION_DOWN && event.repeatCount == 0) {
                release()
                onEscape()
            }
            return true
        }
        val down = when (event.action) {
            KeyEvent.ACTION_DOWN -> true
            KeyEvent.ACTION_UP -> false
            else -> return false
        }
        if (down && event.repeatCount > 0) return KeyboardMouseState.keyBit(event.keyCode) != 0 ||
            event.keyCode == KeyEvent.KEYCODE_W || event.keyCode == KeyEvent.KEYCODE_A ||
            event.keyCode == KeyEvent.KEYCODE_S || event.keyCode == KeyEvent.KEYCODE_D
        if (!state.onKey(event.keyCode, down)) return false
        push()
        return true
    }

    fun onMouseMotion(event: MotionEvent, canCapture: Boolean): Boolean {
        if (!enabled || !KeyboardMouseState.isMouseSource(event.source)) return false
        if (canCapture && (event.actionMasked == MotionEvent.ACTION_BUTTON_PRESS ||
                event.actionMasked == MotionEvent.ACTION_DOWN)
        ) {
            requestCapture()
        }
        return handleMouseEvent(event, relative = false)
    }

    private fun onCapturedPointer(event: MotionEvent): Boolean {
        if (!enabled) {
            release()
            return false
        }
        return handleMouseEvent(event, relative = true)
    }

    private fun handleMouseEvent(event: MotionEvent, relative: Boolean): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_MOVE, MotionEvent.ACTION_HOVER_MOVE -> {
                if (relative && (event.x != 0f || event.y != 0f)) {
                    NativeBridge.nativeLookDelta(
                        lookInvert.right(event.x),
                        lookInvert.down(event.y),
                        event.eventTime * NANOS_PER_MILLI,
                    )
                }
                if (state.onMouseButtons(event.buttonState)) push()
                return relative
            }
            MotionEvent.ACTION_BUTTON_PRESS, MotionEvent.ACTION_BUTTON_RELEASE,
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_UP -> {
                if (state.onMouseButtons(event.buttonState)) push()
                return true
            }
            MotionEvent.ACTION_SCROLL -> {
                val scroll = event.getAxisValue(MotionEvent.AXIS_VSCROLL)
                if (scroll != 0f) {
                    // Tap Y (switch weapon); the runtime's tap_latch preserves the press.
                    push(extraButtons = NativeBridge.Y)
                    push()
                    return true
                }
            }
        }
        return false
    }

    private fun push(extraButtons: Int = 0) {
        val snap = state.snapshot(extraButtons)
        NativeBridge.nativeTouchState(
            snap.buttons, snap.leftTrigger, snap.rightTrigger,
            snap.leftX, snap.leftY, 0f, 0f,
        )
    }

    companion object {
        private const val NANOS_PER_MILLI = 1_000_000L
    }
}
