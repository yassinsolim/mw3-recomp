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

    // Vulkan's sample count bits: bit n set is n samples.
    private val adreno = 1 or 2 or 4
    private val maliG57 = 1 or 4 or 8
    private val names = listOf("Off", "FXAA", "2x", "4x")

    @Test
    fun aChipWithTwoAndFourIsOfferedBothUnderTheirCounts() {
        assertEquals(AntiAliasing.STOPS, AntiAliasing.offered(adreno))
        assertEquals(listOf("Off", "FXAA", "2x", "4x"), AntiAliasing.offered(adreno).map { AntiAliasing.label(it, adreno, names) })
        assertEquals(listOf(1, 1, 2, 4), AntiAliasing.STOPS.map { AntiAliasing.drawn(it, adreno) })
        for (stop in AntiAliasing.STOPS) assertEquals(stop, AntiAliasing.place(stop, adreno))
    }

    @Test
    fun aChipWithNoTwoIsOfferedTheFourItDrawsOnceAndNoTwo() {
        // The Mali-G57 has 4x and 8x: the title's 2x and the forced 4x are both drawn at 4x.
        assertEquals(listOf(1, 1, 4, 4), AntiAliasing.STOPS.map { AntiAliasing.drawn(it, maliG57) })
        val stops = AntiAliasing.offered(maliG57)
        assertEquals(listOf(AntiAliasing.OFF, AntiAliasing.FXAA, AntiAliasing.TWO), stops)
        assertEquals(listOf("Off", "FXAA", "4x"), stops.map { AntiAliasing.label(it, maliG57, names) })
        // A stored 4x is shown at the one stop that draws 4x.
        assertEquals(2, AntiAliasing.place(AntiAliasing.FOUR, maliG57))
        assertEquals(2, AntiAliasing.place(AntiAliasing.TWO, maliG57))
    }

    @Test
    fun aChipWithOnlyTwoOrOnlyEightIsOfferedThatOne() {
        val onlyTwo = 1 or 2
        assertEquals(listOf("Off", "FXAA", "2x"), AntiAliasing.offered(onlyTwo).map { AntiAliasing.label(it, onlyTwo, names) })
        val onlyEight = 1 or 8
        assertEquals(listOf("Off", "FXAA", "8x"), AntiAliasing.offered(onlyEight).map { AntiAliasing.label(it, onlyEight, names) })
        assertEquals(8, AntiAliasing.drawn(AntiAliasing.FOUR, onlyEight))
    }

    @Test
    fun aChipThatCannotMultisampleIsOfferedOffAndTheFilter() {
        assertEquals(listOf(AntiAliasing.OFF, AntiAliasing.FXAA), AntiAliasing.offered(1))
        // What was stored for another chip, or by an older app, shows as off: the runtime draws one sample.
        assertEquals(0, AntiAliasing.place(AntiAliasing.TWO, 1))
        assertEquals(0, AntiAliasing.place(AntiAliasing.FOUR, 1))
        assertEquals(1, AntiAliasing.place(AntiAliasing.FXAA, 1))
    }

    @Test
    fun aChipNotAskedYetIsOfferedAllFourUnderTheTitlesCounts() {
        assertEquals(AntiAliasing.STOPS, AntiAliasing.offered(0))
        assertEquals(names, AntiAliasing.offered(0).map { AntiAliasing.label(it, 0, names) })
        for (stop in AntiAliasing.STOPS) assertEquals(stop, AntiAliasing.place(stop, 0))
    }

    @Test
    fun theOfferedCountsAreTheRuntimesRule() {
        // HostSamples: the forced count is the highest the device has up to it, the title's the lowest from it up.
        val targets = File("../../runtime/gpu/vulkan/renderer_targets.cpp").readText()
        assertTrue(targets.contains("if (bit <= forced && (g.sampleCounts & bit)) return VkSampleCountFlagBits(bit);"))
        assertTrue(targets.contains("for (uint32_t bit = 1u << (guestSamples & 3); bit <= 64; bit <<= 1)"))
        val renderer = File("../../runtime/gpu/vulkan/renderer.cpp").readText()
        assertTrue(renderer.contains("g.drawableCounts.store(depthResolve ? uint32_t(g.sampleCounts)"))
        assertTrue(File("../../runtime/android/jni.cpp").readText().contains("MW2_NATIVE(jint, nativeSampleCounts)"))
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
        assertTrue(settings.contains("prefs.antiAliasing = antiAliasingStops[value]"))
        // Both screens offer the stops the chip draws, which the game's process reports.
        for (screen in listOf(game, settings)) {
            assertTrue(screen.contains("AntiAliasing.offered(sampleCounts)"))
            assertTrue(screen.contains("AntiAliasing.place(prefs.antiAliasing, sampleCounts)"))
        }
        assertTrue(game.contains("prefs.sampleCounts = counts"))
        assertTrue(game.contains("NativeBridge.nativeSampleCounts()"))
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
