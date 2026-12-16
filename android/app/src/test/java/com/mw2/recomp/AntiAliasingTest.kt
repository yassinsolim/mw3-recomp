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
            listOf("MW2_NO_MSAA" to "1", "MW2_MSAA" to null, "MW2_FXAA" to ""),
            AntiAliasing.switches(AntiAliasing.OFF, multisampling = true),
        )
    }

    @Test
    fun fxaaFiltersTheFrameAndStaysAtOneSample() {
        assertEquals(
            listOf("MW2_NO_MSAA" to "1", "MW2_MSAA" to null, "MW2_FXAA" to "1"),
            AntiAliasing.switches(AntiAliasing.FXAA, multisampling = true),
        )
    }

    @Test
    fun twoIsTheTitlesOwnCountAsTheOldSwitchGaveIt() {
        // What GameActivity sent for the switch on: MW2_NO_MSAA empty, and MW2_MSAA not set at all, so the count a
        // player wrote in the .env beside the game folder still stands (settings.cpp skips a name that is set).
        assertEquals(
            listOf("MW2_NO_MSAA" to "", "MW2_MSAA" to null, "MW2_FXAA" to ""),
            AntiAliasing.switches(AntiAliasing.TWO, multisampling = true),
        )
    }

    @Test
    fun fourForcesTheCount() {
        assertEquals(
            listOf("MW2_NO_MSAA" to "", "MW2_MSAA" to "4", "MW2_FXAA" to ""),
            AntiAliasing.switches(AntiAliasing.FOUR, multisampling = true),
        )
    }

    @Test
    fun everyStopWritesEverySwitchSoAnEarlierChoiceLeavesNothingBehind() {
        val names = AntiAliasing.switches(AntiAliasing.OFF, multisampling = true).map { it.first }
        for (stop in AntiAliasing.STOPS) {
            for (multisampling in listOf(true, false)) {
                assertEquals(names, AntiAliasing.switches(stop, multisampling).map { it.first })
            }
        }
    }

    @Test
    fun onlyFourHidesThePlayersOwnCountInATitleThatHasMultisampling() {
        // A null value is taken out of the environment, an empty one would hide the .env's line.
        for (stop in AntiAliasing.STOPS) {
            val count = AntiAliasing.switches(stop, multisampling = true).single { it.first == "MW2_MSAA" }.second
            assertEquals(if (stop == AntiAliasing.FOUR) "4" else null, count)
        }
        val game = File("src/main/java/com/mw2/recomp/GameActivity.kt").readText()
        assertTrue(
            Regex(
                "for \\(\\(name, value\\) in AntiAliasing\\.switches\\(prefs\\.antiAliasing, prefs\\.multisampling\\)\\) \\{\\s*" +
                    "if \\(value != null\\) NativeBridge\\.nativeSetOption\\(name, value\\) " +
                    "else android\\.system\\.Os\\.unsetenv\\(name\\)\\s*\\}",
            ).containsMatchIn(game),
        )
        val settings = File("../../runtime/settings.cpp").readText()
        assertTrue(settings.contains("if (std::getenv(name.c_str())) continue;"))
    }

    @Test
    fun aCountInTheEnvFileWinsAtOffAndFxaaWhereTheTitleHasMultisampling() {
        // The app leaves MW2_MSAA out of the environment at Off and FXAA, so the .env's line is read (settings.cpp),
        // and the runtime lets a count of two or more stand over the MW2_NO_MSAA=1 those stops write (msaa_choice.h).
        for (stop in listOf(AntiAliasing.OFF, AntiAliasing.FXAA)) {
            val switches = AntiAliasing.switches(stop, multisampling = true)
            assertEquals("1", switches.single { it.first == "MW2_NO_MSAA" }.second)
            assertEquals(null, switches.single { it.first == "MW2_MSAA" }.second)
        }
        val renderer = File("../../runtime/gpu/vulkan/renderer.cpp").readText()
        assertTrue(renderer.contains("const bool off = msaa::Off(env::Flag(\"MW2_NO_MSAA\"), env::Number(\"MW2_MSAA\"));"))
        val rule = File("../../runtime/gpu/vulkan/msaa_choice.h").readText()
        assertTrue(rule.contains("constexpr bool Off(bool noMsaa, uint64_t count) { return noMsaa && count <= 1; }"))
    }

    @Test
    fun aTitleWithNoMultisamplingHidesTheEnvFilesCountAtEveryStop() {
        // Written empty, MW2_MSAA is set and so the .env's line is skipped, and it reads as no count: World at War
        // stays at one sample whatever the player wrote.
        for (stop in listOf(AntiAliasing.OFF, AntiAliasing.FXAA, AntiAliasing.TWO)) {
            val switches = AntiAliasing.switches(stop, multisampling = false)
            assertEquals("", switches.single { it.first == "MW2_MSAA" }.second)
        }
        for (stored in AntiAliasing.STOPS) {
            val mode = AntiAliasing.inTitle(stored, multisampling = false)
            assertEquals("", AntiAliasing.switches(mode, multisampling = false).single { it.first == "MW2_MSAA" }.second)
            assertEquals("1", AntiAliasing.switches(mode, multisampling = false).single { it.first == "MW2_NO_MSAA" }.second)
        }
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
        assertEquals(AntiAliasing.STOPS, AntiAliasing.offered(adreno, AntiAliasing.OFF))
        assertEquals(listOf("Off", "FXAA", "2x", "4x"), AntiAliasing.offered(adreno, AntiAliasing.OFF).map { AntiAliasing.label(it, adreno, names) })
        assertEquals(listOf(1, 1, 2, 4), AntiAliasing.STOPS.map { AntiAliasing.drawn(it, adreno) })
        for (stop in AntiAliasing.STOPS) assertEquals(stop, AntiAliasing.place(stop, adreno))
    }

    @Test
    fun aChipWithNoTwoIsOfferedTheFourItDrawsOnceAndNoTwo() {
        // The Mali-G57 has 4x and 8x: the title's 2x and the forced 4x are both drawn at 4x.
        assertEquals(listOf(1, 1, 4, 4), AntiAliasing.STOPS.map { AntiAliasing.drawn(it, maliG57) })
        val stops = AntiAliasing.offered(maliG57, AntiAliasing.OFF)
        assertEquals(listOf(AntiAliasing.OFF, AntiAliasing.FXAA, AntiAliasing.TWO), stops)
        assertEquals(listOf("Off", "FXAA", "4x"), stops.map { AntiAliasing.label(it, maliG57, names) })
        // A stored 4x is shown at the one stop that draws 4x.
        assertEquals(2, AntiAliasing.place(AntiAliasing.FOUR, maliG57))
        assertEquals(2, AntiAliasing.place(AntiAliasing.TWO, maliG57))
    }

    @Test
    fun aChipWithOnlyTwoOrOnlyEightIsOfferedThatOne() {
        val onlyTwo = 1 or 2
        assertEquals(listOf("Off", "FXAA", "2x"), AntiAliasing.offered(onlyTwo, AntiAliasing.OFF).map { AntiAliasing.label(it, onlyTwo, names) })
        val onlyEight = 1 or 8
        assertEquals(listOf("Off", "FXAA", "8x"), AntiAliasing.offered(onlyEight, AntiAliasing.OFF).map { AntiAliasing.label(it, onlyEight, names) })
        assertEquals(8, AntiAliasing.drawn(AntiAliasing.FOUR, onlyEight))
    }

    @Test
    fun aChipThatCannotMultisampleIsOfferedOffAndTheFilter() {
        assertEquals(listOf(AntiAliasing.OFF, AntiAliasing.FXAA), AntiAliasing.offered(1, AntiAliasing.OFF))
        // What was stored for another chip, or by an older app, shows as off: the runtime draws one sample.
        assertEquals(0, AntiAliasing.place(AntiAliasing.TWO, 1))
        assertEquals(0, AntiAliasing.place(AntiAliasing.FOUR, 1))
        assertEquals(1, AntiAliasing.place(AntiAliasing.FXAA, 1))
    }

    @Test
    fun aChipNotAskedYetIsOfferedNoMultisamplingButTheStopInForce() {
        // No game has run on this install: all four offered a Mali-G57 a 2x it does not have.
        val plain = listOf(AntiAliasing.OFF, AntiAliasing.FXAA)
        assertEquals(plain, AntiAliasing.offered(0, AntiAliasing.OFF))
        assertEquals(plain, AntiAliasing.offered(0, AntiAliasing.FXAA))
        // The stop a player already has (the old switch, restored settings) stays, under the title's name.
        assertEquals(plain + AntiAliasing.TWO, AntiAliasing.offered(0, AntiAliasing.TWO))
        assertEquals(plain + AntiAliasing.FOUR, AntiAliasing.offered(0, AntiAliasing.FOUR))
        assertEquals(listOf("Off", "FXAA", "4x"), AntiAliasing.offered(0, AntiAliasing.FOUR).map { AntiAliasing.label(it, 0, names) })
        assertEquals(listOf(0, 1, 2, 2), AntiAliasing.STOPS.map { AntiAliasing.place(it, 0) })
        // Once a game has run, the stop in force changes nothing.
        for (mode in AntiAliasing.STOPS)
            assertEquals(AntiAliasing.offered(maliG57, AntiAliasing.OFF), AntiAliasing.offered(maliG57, mode))
    }

    @Test
    fun aTitleWithNoMultisamplingIsOfferedOffAndTheFilterOnEveryChip() {
        val plain = listOf(AntiAliasing.OFF, AntiAliasing.FXAA)
        // Before a game has run (0) and after, whatever the chip draws and whatever is stored.
        for (chip in listOf(0, 1, adreno, maliG57)) {
            val counts = AntiAliasing.counts(chip, multisampling = false)
            for (stored in AntiAliasing.STOPS) {
                val mode = AntiAliasing.inTitle(stored, multisampling = false)
                assertEquals(plain, AntiAliasing.offered(counts, mode))
                assertEquals(listOf("Off", "FXAA"), AntiAliasing.offered(counts, mode).map { AntiAliasing.label(it, counts, names) })
            }
            // A title that has it is offered by the chip's own counts.
            assertEquals(chip, AntiAliasing.counts(chip, multisampling = true))
        }
    }

    @Test
    fun aMultisampledStopStoredForATitleWithNoneDrawsAsOff() {
        val off = AntiAliasing.switches(AntiAliasing.OFF, multisampling = false)
        for (stored in listOf(AntiAliasing.TWO, AntiAliasing.FOUR)) {
            val mode = AntiAliasing.inTitle(stored, multisampling = false)
            assertEquals(AntiAliasing.OFF, mode)
            assertEquals(off, AntiAliasing.switches(mode, multisampling = false))
            assertEquals("off", AntiAliasing.logName(mode))
            // It is shown at Off's place, on a chip that draws four samples too.
            assertEquals(0, AntiAliasing.place(mode, AntiAliasing.counts(maliG57, multisampling = false)))
        }
        // The old switch left on is the title's multisampling, and off there as well.
        assertEquals(AntiAliasing.OFF, AntiAliasing.inTitle(AntiAliasing.mode(null, true), multisampling = false))
        // Off and the filter are what they were, and a title that has multisampling keeps every stop.
        assertEquals(AntiAliasing.OFF, AntiAliasing.inTitle(AntiAliasing.OFF, multisampling = false))
        assertEquals(AntiAliasing.FXAA, AntiAliasing.inTitle(AntiAliasing.FXAA, multisampling = false))
        for (stop in AntiAliasing.STOPS) assertEquals(stop, AntiAliasing.inTitle(stop, multisampling = true))
    }

    // What DeviceInfo.gpu says (the OpenGL ES driver's strings), the way the chip is named.
    private val adrenoGl = "Adreno (TM) 650 (Qualcomm), OpenGL ES 3.2 V@0676.42; Vulkan 1.1.128 declared"
    private val maliGl = "Mali-G57 (ARM), OpenGL ES 3.2 v1.r38p1; Vulkan 1.1.0 declared"
    private val powervrGl = "PowerVR Rogue GE8320 (Imagination Technologies), OpenGL ES 3.2; Vulkan 1.1.0 declared"
    private val unnamedGl = "OpenGL ES would not say; no Vulkan declared"

    private fun ms(adrenoOnly: Boolean, gpuText: String) = AntiAliasing.multisampling(adrenoOnly) { gpuText }

    @Test
    fun aTitleWhoseMultisamplingIsWholeOnEveryChipHasItOnEveryChip() {
        for (gl in listOf(unnamedGl, adrenoGl, maliGl, powervrGl)) assertTrue(ms(false, gl))
    }

    @Test
    fun worldAtWarHasTheMultisampledStopsOnAQualcommAdrenoAlone() {
        assertTrue(ms(true, adrenoGl))
        // An ARM Mali (the K56's G57 drew it black), a chip that does not name itself, and another maker's.
        assertFalse(ms(true, maliGl))
        assertFalse(ms(true, unnamedGl))
        assertFalse(ms(true, powervrGl))
        assertFalse(ms(true, ""))
    }

    @Test
    fun worldAtWarOnAMaliIsOfferedOffAndTheFilterAndAStoredMultisampledStopDrawsAsOff() {
        val multisampling = ms(true, maliGl)
        val counts = AntiAliasing.counts(maliG57, multisampling)
        val off = AntiAliasing.switches(AntiAliasing.OFF, multisampling)
        for (stored in AntiAliasing.STOPS) {
            val mode = AntiAliasing.inTitle(stored, multisampling)
            assertEquals(if (stored == AntiAliasing.FXAA) AntiAliasing.FXAA else AntiAliasing.OFF, mode)
            assertEquals(listOf(AntiAliasing.OFF, AntiAliasing.FXAA), AntiAliasing.offered(counts, mode))
            assertEquals(listOf("Off", "FXAA"), AntiAliasing.offered(counts, mode).map { AntiAliasing.label(it, counts, names) })
            if (AntiAliasing.multisampled(stored)) {
                assertEquals(off, AntiAliasing.switches(mode, multisampling))
                assertEquals("off", AntiAliasing.logName(mode))
                assertEquals(0, AntiAliasing.place(mode, counts))
            }
        }
        // The old switch left on is the title's multisampling, and off there as well.
        assertEquals(AntiAliasing.OFF, AntiAliasing.inTitle(AntiAliasing.mode(null, true), multisampling))
    }

    @Test
    fun worldAtWarOnAChipNotKnownYetIsOfferedOffAndTheFilterAsOnAMali() {
        // The OpenGL ES driver does not name the chip (or no game has run, so the counts are 0).
        val multisampling = ms(true, unnamedGl)
        for (chip in listOf(0, adreno)) {
            val counts = AntiAliasing.counts(chip, multisampling)
            for (stored in AntiAliasing.STOPS) {
                val mode = AntiAliasing.inTitle(stored, multisampling)
                assertEquals(listOf(AntiAliasing.OFF, AntiAliasing.FXAA), AntiAliasing.offered(counts, mode))
                assertFalse(AntiAliasing.multisampled(mode))
            }
        }
    }

    @Test
    fun worldAtWarOnAnAdrenoIsOfferedTheStopsTheChipDrawsAndKeepsAStoredOne() {
        val multisampling = ms(true, adrenoGl)
        val counts = AntiAliasing.counts(adreno, multisampling)
        assertEquals(adreno, counts)
        assertEquals(listOf("Off", "FXAA", "2x", "4x"), AntiAliasing.offered(counts, AntiAliasing.OFF).map { AntiAliasing.label(it, counts, names) })
        for (stored in AntiAliasing.STOPS) {
            val mode = AntiAliasing.inTitle(stored, multisampling)
            assertEquals(stored, mode)
            assertEquals(stored, AntiAliasing.place(mode, counts))
        }
        // What the run is given: the title's count at 2x, four forced at 4x.
        assertEquals(listOf("MW2_NO_MSAA" to "", "MW2_MSAA" to null, "MW2_FXAA" to ""), AntiAliasing.switches(AntiAliasing.inTitle(AntiAliasing.TWO, multisampling), multisampling))
        assertEquals(listOf("MW2_NO_MSAA" to "", "MW2_MSAA" to "4", "MW2_FXAA" to ""), AntiAliasing.switches(AntiAliasing.inTitle(AntiAliasing.FOUR, multisampling), multisampling))
        assertEquals("4x multisampling", AntiAliasing.logName(AntiAliasing.inTitle(AntiAliasing.FOUR, multisampling)))
        // The old switch left on is the title's own count there.
        assertEquals(AntiAliasing.TWO, AntiAliasing.inTitle(AntiAliasing.mode(null, true), multisampling))
    }

    @Test
    fun aStopChosenOnAnAdrenoIsReadAgainAfterTheChipWasNotKnownAndOffOnAMali() {
        // Prefs keeps the stop and reads it through the chip: the same stored 4x, three phones.
        val stored = AntiAliasing.mode(AntiAliasing.FOUR, null)
        assertEquals(AntiAliasing.FOUR, AntiAliasing.inTitle(stored, ms(true, adrenoGl)))
        assertEquals(AntiAliasing.OFF, AntiAliasing.inTitle(stored, ms(true, maliGl)))
        assertEquals(AntiAliasing.OFF, AntiAliasing.inTitle(stored, ms(true, unnamedGl)))
        assertEquals(AntiAliasing.FOUR, AntiAliasing.inTitle(stored, ms(false, maliGl)))
    }

    // The runtime's two rules on the run's switches and a `.env` line: settings.cpp skips a name that is already set
    // (an empty one included, so a null value leaves the file's line standing), and msaa_choice.h lets
    // MW2_NO_MSAA=1 stand only against a count of one or none. ctest runs the C++ side; this models the pair.
    private fun drawsMultisampled(switches: List<Pair<String, String?>>, envFile: Map<String, String>): Boolean {
        val set = switches.filter { it.second != null }.associate { it.first to it.second!! }
        fun value(name: String): String? = set[name] ?: envFile[name]
        val noMsaa = !value("MW2_NO_MSAA").isNullOrEmpty()
        val count = value("MW2_MSAA")?.toLongOrNull() ?: 0L
        return !(noMsaa && count <= 1)
    }

    @Test
    fun anEnvCountDoesNotMultisampleWorldAtWarOnAMaliOrAChipNotNamedButWinsOnAnAdreno() {
        val env = mapOf("MW2_MSAA" to "4")
        // Mali, another maker, an unnamed chip: every stored stop runs at one sample and the .env's count is hidden.
        for (gl in listOf(maliGl, powervrGl, unnamedGl, "")) {
            val multisampling = ms(true, gl)
            for (stored in AntiAliasing.STOPS) {
                val switches = AntiAliasing.switches(AntiAliasing.inTitle(stored, multisampling), multisampling)
                assertEquals(gl, "1", switches.single { it.first == "MW2_NO_MSAA" }.second)
                assertEquals(gl, "", switches.single { it.first == "MW2_MSAA" }.second)
                assertFalse(gl, drawsMultisampled(switches, env))
            }
        }
        // Adreno at Off: the app leaves the count out, so the .env's 4 wins; without a line it is one sample.
        val adreno = ms(true, adrenoGl)
        val off = AntiAliasing.switches(AntiAliasing.inTitle(AntiAliasing.OFF, adreno), adreno)
        assertEquals(null, off.single { it.first == "MW2_MSAA" }.second)
        assertTrue(drawsMultisampled(off, env))
        assertFalse(drawsMultisampled(off, emptyMap()))
        // Adreno at 4x: the stop's own count, whatever the file says.
        val four = AntiAliasing.switches(AntiAliasing.inTitle(AntiAliasing.FOUR, adreno), adreno)
        assertTrue(drawsMultisampled(four, mapOf("MW2_MSAA" to "2")))
        // A title that is not World at War is as before: the .env's count wins at Off on a Mali.
        assertTrue(drawsMultisampled(AntiAliasing.switches(AntiAliasing.OFF, ms(false, maliGl)), env))
    }

    @Test
    fun worldAtWarIsTheTitleThatNeedsAnAdrenoAndTheAppAsksTheChip() {
        val title = File("src/main/java/com/mw2/recomp/Title.kt").readLines().filter { it.contains("val multisamplingAdrenoOnly") }
        assertEquals(listOf("val multisamplingAdrenoOnly: Boolean = isWaw"), title.map { it.trim() })
        assertEquals(BuildConfig.APPLICATION_ID.startsWith("com.waw."), Title.multisamplingAdrenoOnly)
        assertFalse(File("src/main/java/com/mw2/recomp/Title.kt").readText().contains("hasMultisampling"))
        // The stored value is read through the title's and the chip's rule, and both screens offer by it.
        val prefs = File("src/main/java/com/mw2/recomp/Prefs.kt").readText()
        assertTrue(Regex("get\\(\\) = AntiAliasing\\.inTitle\\(\\s*AntiAliasing\\.mode\\([^;]*?\\),\\s*multisampling,\\s*\\)").containsMatchIn(prefs))
        assertTrue(prefs.contains("get() = AntiAliasing.multisampling(Title.multisamplingAdrenoOnly) { gpuText }"))
        assertTrue(prefs.contains("private val gpuText: String by lazy { DeviceInfo.gpu(app) }"))
        for (screen in listOf("GameActivity.kt", "SettingsActivity.kt")) {
            val text = File("src/main/java/com/mw2/recomp/$screen").readText()
            assertTrue(screen, text.contains("val sampleCounts = AntiAliasing.counts(prefs.sampleCounts, prefs.multisampling)"))
            assertFalse(screen, text.contains("hasMultisampling"))
        }
        val game = File("src/main/java/com/mw2/recomp/GameActivity.kt").readText()
        // The chip is named by the OpenGL ES driver (DeviceInfo.gpu), known on the first start: no native call and
        // no stored vendor.
        assertFalse(game.contains("nativeGpuVendor"))
        assertFalse(prefs.contains("gpuVendor"))
        assertFalse(File("src/main/java/com/mw2/recomp/NativeBridge.kt").readText().contains("nativeGpuVendor"))
        // The run's switches come from the value and the rule as read (the chip's, not the title's alone), so a
        // stored 4x starts World at War on a Mali at one sample with the .env's count hidden.
        assertTrue(game.contains("AntiAliasing.switches(prefs.antiAliasing, prefs.multisampling)"))
    }

    @Test
    fun theOfferedCountsAreTheRuntimesRule() {
        // HostSamples: the forced count is the highest the device has up to it, the title's the lowest from it up.
        val targets = File("../../runtime/gpu/vulkan/renderer_targets.cpp").readText()
        assertTrue(targets.contains("if (bit <= forced && (g.sampleCounts & bit)) return VkSampleCountFlagBits(bit);"))
        assertTrue(targets.contains("for (uint32_t bit = 1u << (guestSamples & 3); bit <= 64; bit <<= 1)"))
        val renderer = File("../../runtime/gpu/vulkan/renderer.cpp").readText()
        assertTrue(renderer.contains("g.drawableCounts.store(depthResolve ? uint32_t(g.sampleCounts)"))
        assertTrue(renderer.contains("uint32_t vk::renderer::SampleCounts() { return g.drawableCounts.load(std::memory_order_relaxed); }"))
        val jni = File("../../runtime/android/jni.cpp").readText()
        assertTrue(jni.contains("MW2_NATIVE(jint, nativeSampleCounts)"))
        assertTrue(jni.contains("return vk::pipeline::Ready() ? jint(vk::renderer::SampleCounts()) : 0;"))
    }

    @Test
    fun theFilterIsOnByItsSwitchAloneAndWorksInTheFramesOwnTexels() {
        // Nothing here runs the shader: these hold the lines a slip would change without a test seeing it.
        val sharpen = File("../../runtime/gpu/vulkan/sharpen.cpp").readText()
        assertTrue(sharpen.contains("env::Flag(\"MW2_FXAA\") ? 1u : 0u"))
        assertTrue(sharpen.contains("{ float(percent) / 100.0f, smooth ? 1.0f : 0.0f,"))
        assertTrue(sharpen.contains("1.0f / float(draw.frameExtent.width ? draw.frameExtent.width : place.extent.width),"))
        assertTrue(sharpen.contains("1.0f / float(draw.frameExtent.height ? draw.frameExtent.height : place.extent.height) },"))
        val presenter = File("../../runtime/gpu/vulkan/presenter.cpp").readText()
        assertTrue(presenter.contains("sharpened.frameExtent = { shown.width, shown.height };"))
        val shader = File("../../runtime/gpu/vulkan/shaders/sharpen.frag").readText()
        assertTrue(shader.contains("const vec3 kBrightness = vec3(0.299, 0.587, 0.114);"))
        assertTrue(shader.contains("if (most - least < max(0.0625, most * 0.125)) return m;"))
        assertTrue(shader.contains("along = clamp(along * scale, vec2(-8.0), vec2(8.0)) * texel;"))
        assertTrue(shader.contains("push.params.y > 0.5"))
    }

    @Test
    fun prefsKeepsTheChoiceAndTheOldSwitchInStep() {
        val prefs = File("src/main/java/com/mw2/recomp/Prefs.kt").readText()
        assertTrue(prefs.contains("private const val KEY_ANTI_ALIASING = \"antiAliasing\""))
        assertTrue(prefs.contains("private const val KEY_MSAA = \"multisampling\""))
        assertTrue(prefs.contains("AntiAliasing.mode("))
        assertTrue(prefs.contains(".putBoolean(KEY_MSAA, AntiAliasing.multisampled(value))"))
        // The old switch is read where this setting never wrote, and only there.
        assertTrue(prefs.contains("if (store.contains(KEY_MSAA)) store.getBoolean(KEY_MSAA, false) else null,"))
    }

    @Test
    fun theRunIsGivenTheStopsSwitchesAndBothScreensOfferIt() {
        val game = File("src/main/java/com/mw2/recomp/GameActivity.kt").readText()
        assertTrue(game.contains("AntiAliasing.switches(prefs.antiAliasing, prefs.multisampling)"))
        assertTrue(game.contains("R.string.menu_anti_aliasing"))
        assertTrue(game.contains("R.array.anti_aliasing_choices"))
        val settings = File("src/main/java/com/mw2/recomp/SettingsActivity.kt").readText()
        assertTrue(settings.contains("R.id.anti_aliasing"))
        assertTrue(settings.contains("prefs.antiAliasing = antiAliasingStops[value]"))
        // Both screens offer the stops the chip draws, which the game's process reports.
        for (screen in listOf(game, settings)) {
            assertTrue(screen.contains("AntiAliasing.offered(sampleCounts, prefs.antiAliasing)"))
            assertTrue(screen.contains("AntiAliasing.place(prefs.antiAliasing, sampleCounts)"))
        }
        assertTrue(game.contains("prefs.sampleCounts = counts"))
        assertTrue(game.contains("NativeBridge.nativeSampleCounts()"))
        // A renderer not ready yet answers 0, which is asked again and never kept.
        assertTrue(Regex("if \\(counts == 0\\) return\\s+sampleCountsKept = true").containsMatchIn(game))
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
            for (word in listOf("FXAA", "2x", "4x", "Mali", "Adreno")) assertTrue("$where: $word", hint.contains(word))
            assertFalse(where, text.contains("name=\"msaa\""))
        }
    }
}
