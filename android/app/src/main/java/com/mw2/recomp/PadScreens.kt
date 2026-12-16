package com.mw2.recomp

import android.app.Dialog
import android.content.Context
import android.content.DialogInterface
import android.view.KeyEvent
import android.view.Window
import android.view.inputmethod.InputMethodManager
import androidx.appcompat.app.AlertDialog
import androidx.appcompat.app.AppCompatActivity
import com.mw2.recomp.GameMenu.Companion.isFromPad

/**
 * A controller's A and B on the app's screens and dialogs while the player
 * has them swapped (PadButtonSwap).
 *
 * No screen but the game reads these two buttons: Android itself makes
 * "select" (the D-pad's centre) of an A no view took and "back" of a B, and
 * it decides that from the key the controller sent, which the app cannot
 * change. So with the swap on the two are taken here before Android sees
 * them go unanswered: B is handed on as the D-pad's centre and A goes back.
 * With the swap off nothing is taken and nothing is different.
 *
 * Not covered: a list that drops down in a window of its own. The app has
 * none; one that is added has Android's own A and B until it is given this.
 */
object PadScreens {

    /** The same key event with another key in it. */
    fun withKeyCode(event: KeyEvent, keyCode: Int): KeyEvent = if (keyCode == event.keyCode) event else KeyEvent(
        event.downTime, event.eventTime, event.action, keyCode, event.repeatCount, event.metaState,
        event.deviceId, event.scanCode, event.flags, event.source,
    )

    /** A controller's key as the swap makes it (PadButtonSwap.keyCode): the one place the game's side is swapped. */
    fun swapped(event: KeyEvent, swap: Boolean): KeyEvent =
        if (swap && event.isFromPad()) withKeyCode(event, PadButtonSwap.keyCode(event.keyCode, true)) else event

    /**
     * Takes a controller's A or B for a window with the swap on: true when
     * it was one of them and has been dealt with. [select] is given the
     * D-pad's centre to hand to the window ([send]); [goBack] is called
     * once, as the button comes up, when [back] saw that press go down in
     * the same window (PadBack).
     */
    fun onKey(event: KeyEvent, swap: Boolean, back: PadBack, select: (KeyEvent) -> Unit, goBack: () -> Unit): Boolean {
        if (!swap || !event.isFromPad()) return false
        when (PadButtonSwap.onScreen(event.keyCode, true)) {
            PadButtonSwap.CONFIRM -> select(withKeyCode(event, KeyEvent.KEYCODE_DPAD_CENTER))
            PadButtonSwap.BACK -> when (event.action) {
                KeyEvent.ACTION_DOWN -> back.down(event.downTime, event.repeatCount)
                KeyEvent.ACTION_UP -> if (back.up(event.downTime, event.isCanceled)) goBack()
            }
            else -> return false
        }
        return true
    }

    /**
     * Hands [window] a key the way the system hands it one: in at the start
     * of the window's own path, not straight to its views. The difference
     * is the first press after the screen was touched. Nothing has the
     * focus then, and it is at the start of that path that Android gives
     * the focus back for a D-pad key; handed to the views alone, "select"
     * did nothing until a D-pad press had been made (seen on an AYN Thor).
     * The key comes back to the window's dispatchKeyEvent as the D-pad's
     * centre, which [onKey] leaves alone.
     */
    fun send(window: Window, event: KeyEvent) {
        val keys = window.context.getSystemService(InputMethodManager::class.java)
        if (keys != null) keys.dispatchKeyEventFromInputMethod(window.decorView, event) else window.superDispatchKeyEvent(event)
    }

    /**
     * Every dialog of the app is built from this, so that its A and B follow
     * the swap as the screen under it does (PadButtonSwapTest holds the
     * sources to it).
     */
    fun dialog(context: Context): AlertDialog.Builder {
        val prefs = Prefs(context)
        val back = PadBack()
        return AlertDialog.Builder(context).setOnKeyListener { dialog: DialogInterface, _, event: KeyEvent ->
            val shown = dialog as? Dialog
            val window = shown?.window
            window != null && onKey(event, prefs.swapFaceButtons, back, { send(window, it) }) {
                @Suppress("DEPRECATION")
                shown.onBackPressed()
            }
        }
    }
}

/** A screen of the app: an activity whose A and B follow the swap. */
open class PadActivity : AppCompatActivity() {
    private val padPrefs by lazy { Prefs(this) }
    private val padBack = PadBack()

    override fun dispatchKeyEvent(event: KeyEvent): Boolean =
        PadScreens.onKey(event, padPrefs.swapFaceButtons, padBack, { PadScreens.send(window, it) }) {
            onBackPressedDispatcher.onBackPressed()
        } || super.dispatchKeyEvent(event)
}
