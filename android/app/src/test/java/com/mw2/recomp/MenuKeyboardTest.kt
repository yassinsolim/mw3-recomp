package com.mw2.recomp

import android.content.Context
import android.os.SystemClock
import android.view.InputDevice
import android.view.KeyEvent
import android.widget.FrameLayout
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/**
 * A physical keyboard in front of the menu. The scrim holds the focus and is clickable, and Android's View
 * turns the keyboard's confirm keys (Enter, the numeric pad's Enter, Space) into a click on the focused view,
 * which the scrim answers by closing the menu. The activity gives a key to the menu first and to the views
 * after it (GameActivity.dispatchKeyEvent), so a confirm key the menu does not take reached the scrim:
 * Space and the numeric pad's Enter closed the menu while Enter took the selected row.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class MenuKeyboardTest {
    private val context: Context get() = RuntimeEnvironment.getApplication()

    private class Menu {
        var taken = 0
        var closed = 0
        val host = FrameLayout(RuntimeEnvironment.getApplication())
        val menu = GameMenu(RuntimeEnvironment.getApplication(), host) { closed++ }

        init {
            menu.open(GameMenu.Page("Menu", listOf(GameMenu.Entry("Resume") { taken++ })))
        }

        /** The key as GameActivity.dispatchKeyEvent gives it: the menu first, the views if the menu does not take it. */
        fun press(keyCode: Int, source: Int = InputDevice.SOURCE_KEYBOARD) {
            val now = SystemClock.uptimeMillis()
            for (action in intArrayOf(KeyEvent.ACTION_DOWN, KeyEvent.ACTION_UP)) {
                val event = KeyEvent(now, now, action, keyCode, 0, 0, 0, 0, 0, source)
                if (!menu.onKey(event)) host.dispatchKeyEvent(event)
            }
        }
    }

    @Test
    fun enterAndTheOthersConfirmKeysOfAKeyboardTakeTheSelectedRowAndNeverCloseTheMenu() {
        for (key in listOf(KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER, KeyEvent.KEYCODE_SPACE)) {
            val menu = Menu()
            menu.press(key)
            assertEquals("${KeyEvent.keyCodeToString(key)} takes the row", 1, menu.taken)
            assertTrue("${KeyEvent.keyCodeToString(key)} leaves the menu open", menu.menu.isOpen)
            assertEquals(0, menu.closed)
        }
    }

    @Test
    fun aKeyTheMenuDoesNotKnowIsNotAClickOnTheScrimEither() {
        for (key in listOf(KeyEvent.KEYCODE_A, KeyEvent.KEYCODE_TAB, KeyEvent.KEYCODE_DPAD_CENTER)) {
            val menu = Menu()
            menu.press(key)
            assertTrue("${KeyEvent.keyCodeToString(key)} leaves the menu open", menu.menu.isOpen)
        }
    }

    @Test
    fun theKeysThatCloseTheMenuStillDo() {
        for (key in listOf(KeyEvent.KEYCODE_MENU, KeyEvent.KEYCODE_BUTTON_START)) {
            val menu = Menu()
            menu.press(key)
            assertFalse("${KeyEvent.keyCodeToString(key)} closes the menu", menu.menu.isOpen)
            assertEquals(1, menu.closed)
        }
    }
}
