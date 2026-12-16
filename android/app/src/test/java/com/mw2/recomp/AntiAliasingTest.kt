package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

/**
 * "Anti-aliasing: Off / FXAA / 2x / 4x": off until the player chooses, the
 * old on/off switch read as what it turned on, the runtime's switches for
 * each stop, and the setting's place in the app and in every language.
 */
class AntiAliasingTest {

    @Test
    fun aNewInstallHasItOff() {
        assertEquals(AntiAliasing.OFF, AntiAliasing.mode(null, null))
        assertEquals(AntiAliasing.OFF, AntiAliasing.mode(null, false))
    }

    @Test
    fun thePlayerWhoHadTheOldSwitchOnKeepsTheTitlesMultisampling() {
        assertEquals(AntiAliasing.TWO, AntiAliasing.mode(null, true))
    }

    @Test
    fun whatTheSettingStoredStandsOverTheOldSwitch() {
        for (stop in AntiAliasing.STOPS) {
            assertEquals(stop, AntiAliasing.mode(stop, true))
            assertEquals(stop, AntiAliasing.mode(stop, false))
            assertEquals(stop, AntiAliasing.mode(stop, null))
        }
    }

    @Test
    fun aStoredValueThatIsNoStopIsOff() {
        assertEquals(AntiAliasing.OFF, AntiAliasing.mode(-1, true))
        assertEquals(AntiAliasing.OFF, AntiAliasing.mode(4, true))
    }

    @Test
    fun theStopsAreTheirOwnIndexes() {
        assertEquals(listOf(0, 1, 2, 3), AntiAliasing.STOPS)
        assertEquals(listOf(AntiAliasing.OFF, AntiAliasing.FXAA, AntiAliasing.TWO, AntiAliasing.FOUR), AntiAliasing.STOPS)
    }

    @Test
    fun offIsTheRuntimesOneSampleAndNothingElse() {
        assertEquals(
            listOf("MW2_NO_MSAA" to "1", "MW2_MSAA" to "", "MW2_FXAA" to ""),
            AntiAliasing.switches(AntiAliasing.OFF),
        )
    }

    @Test
    fun fxaaFiltersTheFrameAndStaysAtOneSample() {
        assertEquals(
            listOf("MW2_NO_MSAA" to "1", "MW2_MSAA" to "", "MW2_FXAA" to "1"),
            AntiAliasing.switches(AntiAliasing.FXAA),
        )
    }

    @Test
    fun twoIsTheTitlesOwnCountAsTheOldSwitchGaveIt() {
        // What GameActivity sent for the switch on: MW2_NO_MSAA empty, and no count forced.
        assertEquals(
            listOf("MW2_NO_MSAA" to "", "MW2_MSAA" to "", "MW2_FXAA" to ""),
            AntiAliasing.switches(AntiAliasing.TWO),
        )
    }

    @Test
    fun fourForcesTheCount() {
        assertEquals(
            listOf("MW2_NO_MSAA" to "", "MW2_MSAA" to "4", "MW2_FXAA" to ""),
            AntiAliasing.switches(AntiAliasing.FOUR),
        )
    }

    @Test
    fun everyStopWritesEverySwitchSoAnEarlierChoiceLeavesNothingBehind() {
        val names = AntiAliasing.switches(AntiAliasing.OFF).map { it.first }
        for (stop in AntiAliasing.STOPS) assertEquals(names, AntiAliasing.switches(stop).map { it.first })
    }

    @Test
    fun onlyTheMultisampledStopsAreMultisampled() {
        assertFalse(AntiAliasing.multisampled(AntiAliasing.OFF))
        assertFalse(AntiAliasing.multisampled(AntiAliasing.FXAA))
        assertTrue(AntiAliasing.multisampled(AntiAliasing.TWO))
        assertTrue(AntiAliasing.multisampled(AntiAliasing.FOUR))
    }

    @Test
    fun theLogNamesEveryStop() {
        assertEquals(
            listOf("off", "FXAA", "the title's multisampling", "4x multisampling"),
            AntiAliasing.STOPS.map { AntiAliasing.logName(it) },
        )
    }

    @Test
    fun prefsKeepsTheChoiceAndTheOldSwitchInStep() {
        val prefs = File("src/main/java/com/mw2/recomp/Prefs.kt").readText()
        assertTrue(prefs.contains("private const val KEY_ANTI_ALIASING = \"antiAliasing\""))
        assertTrue(prefs.contains("private const val KEY_MSAA = \"multisampling\""))
        assertTrue(prefs.contains("AntiAliasing.mode("))
        assertTrue(prefs.contains(".putBoolean(KEY_MSAA, AntiAliasing.multisampled(value))"))
    }

    @Test
    fun theRunIsGivenTheStopsSwitchesAndBothScreensOfferIt() {
        val game = File("src/main/java/com/mw2/recomp/GameActivity.kt").readText()
        assertTrue(game.contains("AntiAliasing.switches(prefs.antiAliasing)"))
        assertTrue(game.contains("R.string.menu_anti_aliasing"))
        assertTrue(game.contains("R.array.anti_aliasing_choices"))
        val settings = File("src/main/java/com/mw2/recomp/SettingsActivity.kt").readText()
        assertTrue(settings.contains("R.id.anti_aliasing"))
        assertTrue(settings.contains("prefs.antiAliasing = value"))
        val layout = File("src/main/res/layout/activity_settings.xml").readText()
        assertTrue(layout.contains("@+id/anti_aliasing\""))
        assertTrue(layout.contains("@string/anti_aliasing_hint"))
        assertFalse(layout.contains("@+id/msaa"))
    }

    @Test
    fun everyLanguageHasTheSettingWithItsFourStops() {
        val folders = File("src/main/res").listFiles { file -> file.name.startsWith("values") && File(file, "strings.xml").isFile }
            .orEmpty().sortedBy { it.name }
        assertEquals(14, folders.size)
        for (folder in folders) {
            val text = File(folder, "strings.xml").readText()
            val where = folder.name
            assertTrue(where, Regex("<string name=\"anti_aliasing\">[^<]*%1\\\$s[^<]*</string>").containsMatchIn(text))
            assertTrue(where, text.contains("<string name=\"anti_aliasing_hint\">"))
            assertTrue(where, text.contains("<string name=\"menu_anti_aliasing\">"))
            val items = Regex("<string-array name=\"anti_aliasing_choices\">(.*?)</string-array>", RegexOption.DOT_MATCHES_ALL)
                .find(text)?.groupValues?.get(1)?.let { body -> Regex("<item>(.*?)</item>").findAll(body).map { it.groupValues[1] }.toList() }
            assertEquals(where, AntiAliasing.STOPS.size, items?.size)
            // The three that are names and counts read the same everywhere; "Off" is the language's own.
            assertEquals(where, listOf("FXAA", "2x", "4x"), items!!.drop(1))
            assertTrue(where, items[0].isNotBlank())
            // The hint names the stops it explains.
            val hint = Regex("<string name=\"anti_aliasing_hint\">(.*?)</string>").find(text)!!.groupValues[1]
            for (word in listOf("FXAA", "2x", "4x", "Mali")) assertTrue("$where: $word", hint.contains(word))
            assertFalse(where, text.contains("name=\"msaa\""))
        }
    }
}
