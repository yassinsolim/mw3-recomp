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
        assertTrue(game.contains("val key = PadScreens.swapped(event, prefs.swapFaceButtons)"))
        for (taker in listOf("help.onKey(", "menu.onKey(", "opensMenu(", "pads.onKey(")) {
            assertTrue("${taker}key) is missing", game.contains(taker + "key)"))
            assertFalse("${taker}event) takes the key as it came", game.contains(taker + "event)"))
        }
    }

    @Test
    fun theScreensAndDialogsAskTheSetting() {
        val screens = File(sources[0].parentFile, "PadScreens.kt").readText()
        assertTrue(screens.contains("PadScreens.onKey(event, padPrefs.swapFaceButtons, "))
        assertTrue(screens.contains("onKey(event, prefs.swapFaceButtons, { window.superDispatchKeyEvent(it) })"))
    }

    @Test
    fun theSwapIsOffUntilThePlayerTurnsItOn() {
        val prefs = File(sources[0].parentFile, "Prefs.kt").readText()
        assertTrue(prefs.contains("store.getBoolean(KEY_SWAP_FACE_BUTTONS, false)"))
    }
}
