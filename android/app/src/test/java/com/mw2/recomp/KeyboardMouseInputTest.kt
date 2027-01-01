package com.mw2.recomp

import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class KeyboardMouseInputTest {
    @Test
    fun wasdNormalizesDiagonalsAndCancelsOpposites() {
        val state = KeyboardMouseState()
        assertFalse(state.active)

        assertTrue(state.onKey(KeyEvent.KEYCODE_W, true))
        assertTrue(state.active)
        assertEquals(0f, state.snapshot().leftX, 1e-4f)
        assertEquals(1f, state.snapshot().leftY, 1e-4f)

        // W + D -> normalized diagonal (~0.7071, 0.7071)
        assertTrue(state.onKey(KeyEvent.KEYCODE_D, true))
        assertEquals(0.7071f, state.snapshot().leftX, 1e-3f)
        assertEquals(0.7071f, state.snapshot().leftY, 1e-3f)

        // Holding opposing A cancels D cleanly.
        assertTrue(state.onKey(KeyEvent.KEYCODE_A, true))
        assertEquals(0f, state.snapshot().leftX, 1e-4f)
        assertEquals(1f, state.snapshot().leftY, 1e-4f)
    }

    @Test
    fun fpsKeyBindingsMapToExpectedPadBits() {
        val state = KeyboardMouseState()
        assertTrue(state.onKey(KeyEvent.KEYCODE_SPACE, true))
        assertTrue(state.onKey(KeyEvent.KEYCODE_SHIFT_LEFT, true))
        assertTrue(state.onKey(KeyEvent.KEYCODE_R, true))
        assertTrue(state.onKey(KeyEvent.KEYCODE_Q, true))
        assertTrue(state.onKey(KeyEvent.KEYCODE_G, true))
        assertEquals(
            NativeBridge.A or NativeBridge.L3 or NativeBridge.X or NativeBridge.LB or NativeBridge.RB,
            state.snapshot().buttons,
        )
        assertFalse(state.onKey(KeyEvent.KEYCODE_VOLUME_UP, true))
    }

    @Test
    fun mouseButtonsDriveTriggersAndEquipmentCleanly() {
        val state = KeyboardMouseState()
        assertTrue(state.onMouseButtons(MotionEvent.BUTTON_PRIMARY or MotionEvent.BUTTON_SECONDARY or MotionEvent.BUTTON_TERTIARY))
        val snap = state.snapshot()
        assertEquals(KeyboardMouseState.TRIGGER_FULL, snap.rightTrigger)
        assertEquals(KeyboardMouseState.TRIGGER_FULL, snap.leftTrigger)
        assertEquals(NativeBridge.R3, snap.buttons)

        assertTrue(state.onMouseButtons(0))
        val cleared = state.snapshot()
        assertEquals(0, cleared.rightTrigger)
        assertEquals(0, cleared.leftTrigger)
        assertEquals(0, cleared.buttons)
    }

    @Test
    fun releaseAllClearsEverythingAndIsIdempotent() {
        val state = KeyboardMouseState()
        assertFalse(state.releaseAll())

        state.onKey(KeyEvent.KEYCODE_W, true)
        state.onKey(KeyEvent.KEYCODE_C, true)
        state.onMouseButtons(MotionEvent.BUTTON_PRIMARY)
        assertTrue(state.releaseAll())
        assertFalse(state.active)
        assertEquals(KeyboardMouseState.Snapshot(0, 0, 0, 0f, 0f), state.snapshot())
        assertFalse(state.releaseAll())
    }

    @Test
    fun rejectsVirtualKeyboardsAndGamepads() {
        assertTrue(KeyboardMouseState.isHardwareKeyboard(InputDevice.SOURCE_KEYBOARD, isVirtual = false))
        assertFalse(KeyboardMouseState.isHardwareKeyboard(InputDevice.SOURCE_KEYBOARD, isVirtual = true))
        assertFalse(
            KeyboardMouseState.isHardwareKeyboard(
                InputDevice.SOURCE_KEYBOARD or InputDevice.SOURCE_GAMEPAD,
                isVirtual = false,
            ),
        )
        assertFalse(
            KeyboardMouseState.isHardwareKeyboard(
                InputDevice.SOURCE_KEYBOARD or InputDevice.SOURCE_JOYSTICK,
                isVirtual = false,
            ),
        )
        assertTrue(KeyboardMouseState.isMouseSource(InputDevice.SOURCE_MOUSE))
        assertTrue(KeyboardMouseState.isMouseSource(InputDevice.SOURCE_MOUSE_RELATIVE))
        assertFalse(KeyboardMouseState.isMouseSource(InputDevice.SOURCE_TOUCHSCREEN))
    }
}
