package com.mw2.recomp

import android.content.Context
import android.view.View
import android.view.ViewGroup
import android.widget.CompoundButton
import android.widget.FrameLayout
import android.widget.TextView
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/**
 * The double tap's row in the game's menu and its switch in Settings say
 * whether it is used (LookSprint.acts), and say it again the moment "Tap the
 * look area to fire" is changed, without the page or the screen being opened
 * again. Mutations that dropped the rebuild or took the wrong order survived
 * until these.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class LookSprintRebuildTest {
    private val context: Context get() = RuntimeEnvironment.getApplication()
    private val sources = File("src/main/java/com/mw2/recomp")

    @Before
    fun anEmptyFile() {
        context.getSharedPreferences("mw2", Context.MODE_PRIVATE).edit().clear().commit()
    }

    private fun texts(view: View, into: MutableList<String> = ArrayList()): List<String> {
        if (view is TextView) into.add(view.text.toString())
        if (view is ViewGroup) for (i in 0 until view.childCount) texts(view.getChildAt(i), into)
        return into
    }

    @Test
    fun theMenusTapToFireRowSetsThePrefAndThenRebuildsThePage() {
        val game = File(sources, "GameActivity.kt").readText()
        val row = game.substringAfter("GameMenu.Choice(getString(R.string.tap_to_fire)").substringBefore("// Read by the on-screen pad as Fire")
        val set = row.indexOf("prefs.tapToFire = it == 1")
        val rebuild = row.indexOf("menu.replace(lookPage())")
        assertTrue(set >= 0)
        // The page is made again after the pref is written, or it shows the old state.
        assertTrue(rebuild > set)
        // The row of the double tap is the information line while a tap fires, a choice when it does not.
        val sprint = game.substringAfter("if (prefs.tapToFire) {\n            rows.add(GameMenu.Info(getString(R.string.look_sprint)")
        assertTrue(sprint.substringBefore("if (gyro.available)").contains("GameMenu.Choice(getString(R.string.look_sprint)"))
        assertTrue(game.contains("GameMenu.Info(getString(R.string.look_sprint), detail = getString(R.string.look_sprint_unavailable), dimmed = true)"))
    }

    @Test
    fun theSettingsSwitchOfTapToFireWritesThePrefAndThenShowsTheDoubleTapAgain() {
        val settings = File(sources, "SettingsActivity.kt").readText()
        val block = settings.substringAfter("switch(R.id.tap_to_fire, prefs.tapToFire) {").substringBefore("}")
        assertTrue(block.indexOf("prefs.tapToFire = it") in 0 until block.indexOf("showLookSprint()"))
        assertTrue(settings.contains("showLookSprint = switch("))
        assertTrue(settings.contains("{ if (prefs.tapToFire) getString(R.string.look_sprint_unavailable) else null }"))
    }

    @Test
    fun aPageMadeAgainReplacesTheRowAndKeepsTheRowChosen() {
        val host = FrameLayout(context)
        val menu = GameMenu(context, host) {}
        fun page(unavailable: Boolean) = GameMenu.Page(
            "Look",
            listOf(
                GameMenu.Choice("Tap to fire", listOf("Off", "On"), if (unavailable) 1 else 0) {},
                if (unavailable) GameMenu.Info("Double tap", detail = "Not while a tap fires", dimmed = true)
                else GameMenu.Choice("Double tap", listOf("Off", "On"), 0) {},
            ),
        )
        menu.open(page(unavailable = false))
        assertFalse(texts(host).contains("Not while a tap fires"))
        menu.replace(page(unavailable = true))
        assertTrue(texts(host).contains("Not while a tap fires"))
        menu.replace(page(unavailable = false))
        assertFalse(texts(host).contains("Not while a tap fires"))
    }

    @Test
    fun theSettingsScreenShowsTheDoubleTapSwitchOffAtOnceWhenTapToFireIsSwitchedOn() {
        // The settings screen asks for the phone's graphics chip (DeviceInfo.gpu), which Robolectric's package manager cannot say; it is kept.
        File(context.filesDir, "gpu.txt").writeText(android.os.Build.FINGERPRINT + "\nTest GPU\n")
        val activity = Robolectric.buildActivity(SettingsActivity::class.java).create().start().resume().get()
        val tap = activity.findViewById<CompoundButton>(R.id.tap_to_fire)
        val sprint = activity.findViewById<CompoundButton>(R.id.look_sprint)
        assertNotNull(tap)
        assertNotNull(sprint)
        assertFalse(tap.isChecked)
        assertTrue(sprint.isEnabled)
        tap.performClick()
        assertTrue(tap.isChecked)
        assertFalse("the double tap's switch still offers itself while a tap fires", sprint.isEnabled)
        tap.performClick()
        assertFalse(tap.isChecked)
        assertTrue("the double tap's switch stays unavailable after a tap stops firing", sprint.isEnabled)
    }

    @Test
    fun theMenuHoldsTheFocusSoTheFirstDpadKeyAfterATouchIsNotSwallowed() {
        val host = FrameLayout(context)
        val menu = GameMenu(context, host) {}
        menu.open(GameMenu.Page("Menu", listOf(GameMenu.Entry("Resume") {})))
        val scrim = host.getChildAt(host.childCount - 1)
        // Android swallows the first navigation key after a touch only when no view has the focus, or the one
        // that has it looks to its children first (ViewRootImpl.checkForLeavingTouchModeAndConsume).
        assertTrue(scrim.isFocusableInTouchMode)
        assertEquals((scrim as ViewGroup).descendantFocusability, ViewGroup.FOCUS_BLOCK_DESCENDANTS)
        assertTrue(scrim.hasFocus() || scrim.isFocused || host.findFocus() != null)
        assertSame(scrim, host.findFocus())
    }
}
