package com.mw2.recomp

import android.view.KeyEvent

/**
 * "Swap A/B and X/Y on controllers" (Prefs.swapFaceButtons, off unless the
 * player turns it on): the button a controller reports as A acts as B and B
 * as A, X as Y and Y as X. It is for the handhelds and pads whose four
 * buttons are lettered the Nintendo way, for a player whose thumb knows that
 * layout.
 *
 * It changes which button does what and nothing that is drawn: the titles'
 * own prompts are pictures of the Xbox 360's buttons inside the game, and
 * they go on showing the letter the game means, not the one on the button.
 *
 * The change is made in one place for the game and everything over it, as a
 * controller's key comes into GameActivity ([keyCode], once, before the
 * help, the menu and the pad's state see the key). The screens that are not
 * the game read no pad buttons themselves: Android turns an A nobody took
 * into "select" and a B into "back". For those, and for every dialog,
 * [onScreen] says what a button is while the swap is on (PadScreens.kt).
 */
object PadButtonSwap {

    /** The key a controller's key counts as: itself with the swap off, and for every key but the four letters. */
    fun keyCode(keyCode: Int, swap: Boolean): Int =
        if (!swap) keyCode else when (keyCode) {
            KeyEvent.KEYCODE_BUTTON_A -> KeyEvent.KEYCODE_BUTTON_B
            KeyEvent.KEYCODE_BUTTON_B -> KeyEvent.KEYCODE_BUTTON_A
            KeyEvent.KEYCODE_BUTTON_X -> KeyEvent.KEYCODE_BUTTON_Y
            KeyEvent.KEYCODE_BUTTON_Y -> KeyEvent.KEYCODE_BUTTON_X
            else -> keyCode
        }

    /** Left to Android: the swap is off, or the key is not A or B. */
    const val PASS = 0

    /** The key selects what has the focus. */
    const val CONFIRM = 1

    /** The key goes back. */
    const val BACK = 2

    /**
     * What a controller's key is to a screen or a dialog of the app outside
     * the game: with the swap on, the button reported as B selects and the
     * one reported as A goes back; everything else, and everything with the
     * swap off, is Android's to decide as it always was.
     */
    fun onScreen(keyCode: Int, swap: Boolean): Int =
        if (!swap) PASS else when (keyCode) {
            KeyEvent.KEYCODE_BUTTON_B -> CONFIRM
            KeyEvent.KEYCODE_BUTTON_A -> BACK
            else -> PASS
        }

    /** The letter of one of the four keys, for the log; null for any other key. */
    fun letter(keyCode: Int): String? = when (keyCode) {
        KeyEvent.KEYCODE_BUTTON_A -> "A"
        KeyEvent.KEYCODE_BUTTON_B -> "B"
        KeyEvent.KEYCODE_BUTTON_X -> "X"
        KeyEvent.KEYCODE_BUTTON_Y -> "Y"
        else -> null
    }
}

/**
 * A controller's "back" in one window of the app while the swap is on
 * (PadScreens.onKey): the window goes back as the button comes up, and only
 * when that press went down in the same window. A button held while a
 * dialog opens, or let go over a screen that has just appeared, comes up in
 * a window that never saw it go down and is no "back" there, which is the
 * rule Android's own back keeps.
 */
class PadBack {
    private var downTime = NONE

    /** The button went down in this window; the repeat of a press that began elsewhere begins nothing. */
    fun down(downTime: Long, repeat: Int) {
        if (repeat == 0) this.downTime = downTime
    }

    /** The button came up: true when this window saw the same press go down and Android did not call it off. */
    fun up(downTime: Long, canceled: Boolean): Boolean {
        val mine = this.downTime != NONE && this.downTime == downTime
        this.downTime = NONE
        return mine && !canceled
    }

    private companion object {
        const val NONE = Long.MIN_VALUE
    }
}

/**
 * The swap the game's keys were last given with. The setting can change
 * under a game that is running: in the menu over it, and in Settings while
 * the game waits behind it (the game is a process of its own and reads the
 * setting as each key comes). A change counts from the next key, and
 * [changedTo] tells the game's screen of it once: every button is let go
 * before that key is given, because a button that went down as A and came
 * up as B would leave the game's A held for good.
 */
class SwapInUse {
    private var on: Boolean? = null

    /** True when [now] is not what the key before was given with; never for the first that is asked about. */
    fun changedTo(now: Boolean): Boolean {
        val changed = on != null && on != now
        on = now
        return changed
    }
}

/** The game's button for each key a controller sends (the Xbox 360 pad's bits, NativeBridge); 0 for a key that is none. */
object PadButtons {
    fun bitFor(keyCode: Int): Int = when (keyCode) {
        KeyEvent.KEYCODE_BUTTON_A -> NativeBridge.A
        KeyEvent.KEYCODE_BUTTON_B -> NativeBridge.B
        KeyEvent.KEYCODE_BUTTON_X -> NativeBridge.X
        KeyEvent.KEYCODE_BUTTON_Y -> NativeBridge.Y
        KeyEvent.KEYCODE_BUTTON_L1 -> NativeBridge.LB
        KeyEvent.KEYCODE_BUTTON_R1 -> NativeBridge.RB
        KeyEvent.KEYCODE_BUTTON_THUMBL -> NativeBridge.L3
        KeyEvent.KEYCODE_BUTTON_THUMBR -> NativeBridge.R3
        KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_MENU -> NativeBridge.START
        KeyEvent.KEYCODE_BUTTON_SELECT -> NativeBridge.BACK
        KeyEvent.KEYCODE_DPAD_UP -> NativeBridge.UP
        KeyEvent.KEYCODE_DPAD_DOWN -> NativeBridge.DOWN
        KeyEvent.KEYCODE_DPAD_LEFT -> NativeBridge.LEFT
        KeyEvent.KEYCODE_DPAD_RIGHT -> NativeBridge.RIGHT
        else -> 0
    }
}
