package com.mw2.recomp

import android.view.KeyEvent
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * "Swap A/B and X/Y on controllers": off, every key is the key it was; on,
 * the four letters change places and nothing else does; and the sources
 * swap in one place only, so that no key is swapped twice.
 */
class PadButtonSwapTest {

    private val letters = intArrayOf(
        KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_BUTTON_X, KeyEvent.KEYCODE_BUTTON_Y,
    )

    /** Every key code Android has, and a few past the end. */
    private val everyKey = 0..400

    @Test
    fun offEveryKeyIsItself() {
        for (key in everyKey) {
            assertEquals(key, PadButtonSwap.keyCode(key, swap = false))
            assertEquals(PadButtonSwap.PASS, PadButtonSwap.onScreen(key, swap = false))
            // And so the game is given the button it always was.
            assertEquals(PadButtons.bitFor(key), PadButtons.bitFor(PadButtonSwap.keyCode(key, swap = false)))
        }
    }

    @Test
    fun onTheFourLettersChangePlaces() {
        assertEquals(KeyEvent.KEYCODE_BUTTON_B, PadButtonSwap.keyCode(KeyEvent.KEYCODE_BUTTON_A, true))
        assertEquals(KeyEvent.KEYCODE_BUTTON_A, PadButtonSwap.keyCode(KeyEvent.KEYCODE_BUTTON_B, true))
        assertEquals(KeyEvent.KEYCODE_BUTTON_Y, PadButtonSwap.keyCode(KeyEvent.KEYCODE_BUTTON_X, true))
        assertEquals(KeyEvent.KEYCODE_BUTTON_X, PadButtonSwap.keyCode(KeyEvent.KEYCODE_BUTTON_Y, true))
    }

    @Test
    fun onNothingElseChanges() {
        for (key in everyKey) {
            if (key in letters) continue
            assertEquals(key, PadButtonSwap.keyCode(key, swap = true))
            assertEquals(PadButtons.bitFor(key), PadButtons.bitFor(PadButtonSwap.keyCode(key, swap = true)))
        }
    }

    @Test
    fun onTheGameIsGivenTheOtherLetter() {
        fun given(key: Int) = PadButtons.bitFor(PadButtonSwap.keyCode(key, swap = true))
        assertEquals(NativeBridge.B, given(KeyEvent.KEYCODE_BUTTON_A))
        assertEquals(NativeBridge.A, given(KeyEvent.KEYCODE_BUTTON_B))
        assertEquals(NativeBridge.Y, given(KeyEvent.KEYCODE_BUTTON_X))
        assertEquals(NativeBridge.X, given(KeyEvent.KEYCODE_BUTTON_Y))
    }

    @Test
    fun theTableOfTheGamesButtonsIsWhatItWas() {
        assertEquals(NativeBridge.A, PadButtons.bitFor(KeyEvent.KEYCODE_BUTTON_A))
        assertEquals(NativeBridge.B, PadButtons.bitFor(KeyEvent.KEYCODE_BUTTON_B))
        assertEquals(NativeBridge.X, PadButtons.bitFor(KeyEvent.KEYCODE_BUTTON_X))
        assertEquals(NativeBridge.Y, PadButtons.bitFor(KeyEvent.KEYCODE_BUTTON_Y))
        assertEquals(NativeBridge.LB, PadButtons.bitFor(KeyEvent.KEYCODE_BUTTON_L1))
        assertEquals(NativeBridge.RB, PadButtons.bitFor(KeyEvent.KEYCODE_BUTTON_R1))
        assertEquals(NativeBridge.L3, PadButtons.bitFor(KeyEvent.KEYCODE_BUTTON_THUMBL))
        assertEquals(NativeBridge.R3, PadButtons.bitFor(KeyEvent.KEYCODE_BUTTON_THUMBR))
        assertEquals(NativeBridge.START, PadButtons.bitFor(KeyEvent.KEYCODE_BUTTON_START))
        assertEquals(NativeBridge.START, PadButtons.bitFor(KeyEvent.KEYCODE_MENU))
        assertEquals(NativeBridge.BACK, PadButtons.bitFor(KeyEvent.KEYCODE_BUTTON_SELECT))
        assertEquals(NativeBridge.UP, PadButtons.bitFor(KeyEvent.KEYCODE_DPAD_UP))
        assertEquals(NativeBridge.DOWN, PadButtons.bitFor(KeyEvent.KEYCODE_DPAD_DOWN))
        assertEquals(NativeBridge.LEFT, PadButtons.bitFor(KeyEvent.KEYCODE_DPAD_LEFT))
        assertEquals(NativeBridge.RIGHT, PadButtons.bitFor(KeyEvent.KEYCODE_DPAD_RIGHT))
        assertEquals(0, PadButtons.bitFor(KeyEvent.KEYCODE_SPACE))
    }

    @Test
    fun swappingTwiceIsNotSwapping() {
        // What a second place that swapped would do: the reason there is one.
        for (key in everyKey) {
            assertEquals(key, PadButtonSwap.keyCode(PadButtonSwap.keyCode(key, true), true))
        }
    }

    @Test
    fun onScreensBSelectsAndAGoesBack() {
        assertEquals(PadButtonSwap.CONFIRM, PadButtonSwap.onScreen(KeyEvent.KEYCODE_BUTTON_B, true))
        assertEquals(PadButtonSwap.BACK, PadButtonSwap.onScreen(KeyEvent.KEYCODE_BUTTON_A, true))
        for (key in everyKey) {
            if (key == KeyEvent.KEYCODE_BUTTON_A || key == KeyEvent.KEYCODE_BUTTON_B) continue
            assertEquals(PadButtonSwap.PASS, PadButtonSwap.onScreen(key, true))
        }
    }

    private val sources = File("src/main/java/com/mw2/recomp").listFiles { file -> file.extension == "kt" }.orEmpty()

    @Test
    fun theSourcesSwapInOnePlace() {
        assertTrue(sources.size > 50)
        // PadButtonSwap.keyCode is called by PadScreens.swapped and by nothing else ...
        val callers = sources.filter { it.name != "PadButtonSwap.kt" && it.readText().contains("PadButtonSwap.keyCode(") }
        assertEquals(listOf("PadScreens.kt"), callers.map { it.name })
        assertEquals(1, Regex("""PadButtonSwap\.keyCode\(""").findAll(File(sources[0].parentFile, "PadScreens.kt").readText()).count())
        // ... and that by the game's screen, once, as a key comes in.
        val swaps = sources.flatMap { file ->
            Regex("""PadScreens\.swapped\(""").findAll(file.readText()).map { file.name }.toList()
        }
        assertEquals(listOf("GameActivity.kt"), swaps)
        // The pad's state is made of the keys as they are handed to it: no swap of its own.
        val pad = File(sources[0].parentFile, "GamepadInput.kt").readText()
        assertTrue(pad.contains("PadButtons.bitFor(event.keyCode)"))
        assertFalse(pad.contains("PadButtonSwap"))
        assertFalse(pad.contains("swapFaceButtons"))
    }

    @Test
    fun everyScreenAndDialogFollowsTheSwap() {
        for (file in sources) {
            if (file.name == "PadScreens.kt") continue
            val text = file.readText()
            // A dialog built any other way has Android's own A and B whatever the player chose.
            assertFalse("${file.name} builds a dialog without PadScreens.dialog", text.contains("AlertDialog.Builder("))
            assertFalse("${file.name} has a screen that is not a PadActivity", text.contains(": AppCompatActivity()"))
        }
    }

    @Test
    fun theGameIsHandedTheKeyThatWasSwapped() {
        // The help, the menu, the menu's chord and the pad's state all take the swapped key; the key as it came
        // goes on only to PadActivity, which swaps for the screens itself.
        val game = File(sources[0].parentFile, "GameActivity.kt").readText()
        assertTrue(game.contains("val swap = prefs.swapFaceButtons"))
        assertTrue(game.contains("val key = PadScreens.swapped(event, swap)"))
        for (taker in listOf("help.onKey(", "menu.onKey(", "opensMenu(", "pads.onKey(")) {
            assertTrue("${taker}key) is missing", game.contains(taker + "key)"))
            assertFalse("${taker}event) takes the key as it came", game.contains(taker + "event)"))
        }
    }

    @Test
    fun theScreensAndDialogsAskTheSetting() {
        val screens = File(sources[0].parentFile, "PadScreens.kt").readText()
        assertTrue(screens.contains("PadScreens.onKey(event, padPrefs.swapFaceButtons, padBack, { PadScreens.send(window, it) })"))
        assertTrue(screens.contains("onKey(event, prefs.swapFaceButtons, back, { send(window, it) })"))
        // "Select" goes in at the start of the window's path, where Android gives the focus back after a touch
        // of the screen; handed to the views alone it did nothing until a D-pad press (seen on an AYN Thor).
        assertTrue(screens.contains("keys.dispatchKeyEventFromInputMethod(window.decorView, event)"))
        // "Back" is the press and the release of one press in one window.
        assertTrue(screens.contains("KeyEvent.ACTION_DOWN -> back.down(event.downTime, event.repeatCount)"))
        assertTrue(screens.contains("KeyEvent.ACTION_UP -> if (back.up(event.downTime, event.isCanceled)) goBack()"))
        assertTrue(screens.contains("val back = PadBack()"))
        assertTrue(screens.contains("private val padBack = PadBack()"))
    }

    @Test
    fun backIsThePressAndTheReleaseOfOnePressInOneWindow() {
        // Down and up of one press: back, once. Its repeats while held change nothing.
        val back = PadBack()
        back.down(100, repeat = 0)
        back.down(100, repeat = 1)
        assertTrue(back.up(100, canceled = false))
        assertFalse(back.up(100, canceled = false))
        // The button comes up in a window that never saw it go down (held while a dialog opened): no back.
        assertFalse(PadBack().up(100, canceled = false))
        // Only the repeats of a press that began elsewhere arrive, then its release: no back.
        val late = PadBack()
        late.down(100, repeat = 3)
        assertFalse(late.up(100, canceled = false))
        // The release of another press than the one seen going down.
        val other = PadBack()
        other.down(100, repeat = 0)
        assertFalse(other.up(250, canceled = false))
        assertFalse(other.up(100, canceled = false))
        // A press Android called off (the window lost the focus under it).
        val off = PadBack()
        off.down(100, repeat = 0)
        assertFalse(off.up(100, canceled = true))
        // Each window has its own: the press the screen saw is not the dialog's.
        val screen = PadBack()
        val dialog = PadBack()
        screen.down(100, repeat = 0)
        assertFalse(dialog.up(100, canceled = false))
        assertTrue(screen.up(100, canceled = false))
    }

    /** The pad's buttons as GamepadInput keeps them: a bit set as its key goes down, cleared as it comes up, none after release(). */
    private class Held {
        var bits = 0
        fun key(keyCode: Int, down: Boolean) {
            val bit = PadButtons.bitFor(keyCode)
            bits = if (down) bits or bit else bits and bit.inv()
        }
    }

    /** GameActivity.dispatchKeyEvent for one key: the swap is read as the key comes, and with [inUse] every button is let go when it changed. */
    private fun give(held: Held, inUse: SwapInUse?, sent: Int, down: Boolean, swap: Boolean) {
        if (inUse != null && inUse.changedTo(swap)) held.bits = 0
        held.key(PadButtonSwap.keyCode(sent, swap), down)
    }

    @Test
    fun aSwapChangedUnderAHeldButtonLeavesNothingHeld() {
        for (from in listOf(false, true)) for (sent in letters) {
            val was = PadButtons.bitFor(PadButtonSwap.keyCode(sent, from))
            val now = PadButtons.bitFor(PadButtonSwap.keyCode(sent, !from))
            // Without the rule the button goes down under one name and comes up under the other: the first stays held.
            val stuck = Held()
            give(stuck, null, sent, down = true, swap = from)
            give(stuck, null, sent, down = false, swap = !from)
            assertEquals(was, stuck.bits)
            // With it every button is let go before the first key that is given with the new setting.
            val held = Held()
            val inUse = SwapInUse()
            give(held, inUse, sent, down = true, swap = from)
            assertEquals(was, held.bits)
            give(held, inUse, sent, down = false, swap = !from)
            assertEquals(0, held.bits)
            // The next press is held and let go under its new name.
            give(held, inUse, sent, down = true, swap = !from)
            assertEquals(now, held.bits)
            give(held, inUse, sent, down = false, swap = !from)
            assertEquals(0, held.bits)
        }
    }

    @Test
    fun theSwapInUseTellsOfAChangeOnce() {
        val inUse = SwapInUse()
        // The first key of a run: nothing was given before it.
        assertFalse(inUse.changedTo(true))
        assertFalse(inUse.changedTo(true))
        assertTrue(inUse.changedTo(false))
        assertFalse(inUse.changedTo(false))
        assertTrue(inUse.changedTo(true))
    }

    @Test
    fun theGameLetsGoWhenTheSwapChanged() {
        val game = File(sources[0].parentFile, "GameActivity.kt").readText()
        // As each key comes, and when the menu over the game changes it; the run's first log line sets what is in use.
        assertTrue(game.contains("if (swapInUse.changedTo(swap)) faceButtonsChangedOver()"))
        assertTrue(game.contains("if (swapInUse.changedTo(on)) faceButtonsChangedOver()"))
        assertTrue(game.contains("swapInUse.changedTo(prefs.swapFaceButtons)\n        logFaceButtonSwap()"))
        val letGo = game.substringAfter("private fun faceButtonsChangedOver() {").substringBefore("}")
        // The buttons only: a stick held through the change must keep its value (PadHeldTest).
        assertTrue(letGo.contains("pads.releaseButtons()"))
        assertFalse(letGo.contains("pads.release()"))
        assertTrue(letGo.contains("faceButtonsLogged = 0"))
        assertTrue(letGo.contains("logFaceButtonSwap()"))
    }

    @Test
    fun theSwapIsOffUntilThePlayerTurnsItOn() {
        val prefs = File(sources[0].parentFile, "Prefs.kt").readText()
        assertTrue(prefs.contains("store.getBoolean(KEY_SWAP_FACE_BUTTONS, false)"))
    }
}
