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
            AntiAliasing.switches(AntiAliasing.OFF),
        )
    }

    @Test
    fun fxaaFiltersTheFrameAndStaysAtOneSample() {
        assertEquals(
            listOf("MW2_NO_MSAA" to "1", "MW2_MSAA" to null, "MW2_FXAA" to "1"),
            AntiAliasing.switches(AntiAliasing.FXAA),
        )
    }

    @Test
    fun twoIsTheTitlesOwnCountAsTheOldSwitchGaveIt() {
        // What GameActivity sent for the switch on: MW2_NO_MSAA empty, and MW2_MSAA not set at all, so the count a
        // player wrote in the .env beside the game folder still stands (settings.cpp skips a name that is set).
        assertEquals(
            listOf("MW2_NO_MSAA" to "", "MW2_MSAA" to null, "MW2_FXAA" to ""),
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
    fun onlyFourHidesThePlayersOwnCount() {
        // A null value is taken out of the environment, an empty one would hide the .env's line.
        for (stop in AntiAliasing.STOPS) {
            val count = AntiAliasing.switches(stop).single { it.first == "MW2_MSAA" }.second
            assertEquals(if (stop == AntiAliasing.FOUR) "4" else null, count)
        }
        val game = File("src/main/java/com/mw2/recomp/GameActivity.kt").readText()
        assertTrue(
            Regex(
                "for \\(\\(name, value\\) in AntiAliasing\\.switches\\(prefs\\.antiAliasing\\)\\) \\{\\s*" +
                    "if \\(value != null\\) NativeBridge\\.nativeSetOption\\(name, value\\) " +
                    "else android\\.system\\.Os\\.unsetenv\\(name\\)\\s*\\}",
            ).containsMatchIn(game),
        )
        val settings = File("../../runtime/settings.cpp").readText()
        assertTrue(settings.contains("if (std::getenv(name.c_str())) continue;"))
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
        val off = AntiAliasing.switches(AntiAliasing.OFF)
        for (stored in listOf(AntiAliasing.TWO, AntiAliasing.FOUR)) {
            val mode = AntiAliasing.inTitle(stored, multisampling = false)
            assertEquals(AntiAliasing.OFF, mode)
            assertEquals(off, AntiAliasing.switches(mode))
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

    // Vulkan's vendorIDs as the renderer reports them; 0 before a game has run on the install.
    private val unknown = 0
    private val qualcomm = 0x5143
    private val arm = 0x13B5
    private val imagination = 0x1010

    @Test
    fun theVendorIdsAreVulkansOwn() {
        assertEquals(qualcomm, AntiAliasing.VENDOR_QUALCOMM)
        assertEquals(arm, AntiAliasing.VENDOR_ARM)
    }

    @Test
    fun aTitleWhoseMultisamplingIsWholeOnEveryChipHasItOnEveryChip() {
        for (vendor in listOf(unknown, qualcomm, arm, imagination)) assertTrue(AntiAliasing.multisampling(adrenoOnly = false, vendor = vendor))
    }

    @Test
    fun worldAtWarHasTheMultisampledStopsOnAQualcommAdrenoAlone() {
        assertTrue(AntiAliasing.multisampling(adrenoOnly = true, vendor = qualcomm))
        // An ARM Mali (the K56's G57 drew it black), a chip not known yet, and a chip nobody looked at.
        assertFalse(AntiAliasing.multisampling(adrenoOnly = true, vendor = arm))
        assertFalse(AntiAliasing.multisampling(adrenoOnly = true, vendor = unknown))
        assertFalse(AntiAliasing.multisampling(adrenoOnly = true, vendor = imagination))
    }

    @Test
    fun worldAtWarOnAMaliIsOfferedOffAndTheFilterAndAStoredMultisampledStopDrawsAsOff() {
        val multisampling = AntiAliasing.multisampling(adrenoOnly = true, vendor = arm)
        val counts = AntiAliasing.counts(maliG57, multisampling)
        val off = AntiAliasing.switches(AntiAliasing.OFF)
        for (stored in AntiAliasing.STOPS) {
            val mode = AntiAliasing.inTitle(stored, multisampling)
            assertEquals(if (stored == AntiAliasing.FXAA) AntiAliasing.FXAA else AntiAliasing.OFF, mode)
            assertEquals(listOf(AntiAliasing.OFF, AntiAliasing.FXAA), AntiAliasing.offered(counts, mode))
            assertEquals(listOf("Off", "FXAA"), AntiAliasing.offered(counts, mode).map { AntiAliasing.label(it, counts, names) })
            if (AntiAliasing.multisampled(stored)) {
                assertEquals(off, AntiAliasing.switches(mode))
                assertEquals("off", AntiAliasing.logName(mode))
                assertEquals(0, AntiAliasing.place(mode, counts))
            }
        }
        // The old switch left on is the title's multisampling, and off there as well.
        assertEquals(AntiAliasing.OFF, AntiAliasing.inTitle(AntiAliasing.mode(null, true), multisampling))
    }

    @Test
    fun worldAtWarOnAChipNotKnownYetIsOfferedOffAndTheFilterAsOnAMali() {
        // No game has run on the install: the vendor is 0, and so are the counts.
        val multisampling = AntiAliasing.multisampling(adrenoOnly = true, vendor = unknown)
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
        val multisampling = AntiAliasing.multisampling(adrenoOnly = true, vendor = qualcomm)
        val counts = AntiAliasing.counts(adreno, multisampling)
        assertEquals(adreno, counts)
        assertEquals(listOf("Off", "FXAA", "2x", "4x"), AntiAliasing.offered(counts, AntiAliasing.OFF).map { AntiAliasing.label(it, counts, names) })
        for (stored in AntiAliasing.STOPS) {
            val mode = AntiAliasing.inTitle(stored, multisampling)
            assertEquals(stored, mode)
            assertEquals(stored, AntiAliasing.place(mode, counts))
        }
        // What the run is given: the title's count at 2x, four forced at 4x.
        assertEquals(listOf("MW2_NO_MSAA" to "", "MW2_MSAA" to null, "MW2_FXAA" to ""), AntiAliasing.switches(AntiAliasing.inTitle(AntiAliasing.TWO, multisampling)))
        assertEquals(listOf("MW2_NO_MSAA" to "", "MW2_MSAA" to "4", "MW2_FXAA" to ""), AntiAliasing.switches(AntiAliasing.inTitle(AntiAliasing.FOUR, multisampling)))
        assertEquals("4x multisampling", AntiAliasing.logName(AntiAliasing.inTitle(AntiAliasing.FOUR, multisampling)))
        // The old switch left on is the title's own count there.
        assertEquals(AntiAliasing.TWO, AntiAliasing.inTitle(AntiAliasing.mode(null, true), multisampling))
    }

    @Test
    fun aStopChosenOnAnAdrenoIsReadAgainAfterTheChipWasNotKnownAndOffOnAMali() {
        // Prefs keeps the stop and reads it through the chip: the same stored 4x, three phones.
        val stored = AntiAliasing.mode(AntiAliasing.FOUR, null)
        assertEquals(AntiAliasing.FOUR, AntiAliasing.inTitle(stored, AntiAliasing.multisampling(true, qualcomm)))
        assertEquals(AntiAliasing.OFF, AntiAliasing.inTitle(stored, AntiAliasing.multisampling(true, arm)))
        assertEquals(AntiAliasing.OFF, AntiAliasing.inTitle(stored, AntiAliasing.multisampling(true, unknown)))
        assertEquals(AntiAliasing.FOUR, AntiAliasing.inTitle(stored, AntiAliasing.multisampling(false, arm)))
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
        assertTrue(prefs.contains("get() = AntiAliasing.multisampling(Title.multisamplingAdrenoOnly, gpuVendor)"))
        assertTrue(prefs.contains("private const val KEY_GPU_VENDOR = \"gpuVendor\""))
        for (screen in listOf("GameActivity.kt", "SettingsActivity.kt")) {
            val text = File("src/main/java/com/mw2/recomp/$screen").readText()
            assertTrue(screen, text.contains("val sampleCounts = AntiAliasing.counts(prefs.sampleCounts, prefs.multisampling)"))
            assertFalse(screen, text.contains("hasMultisampling"))
        }
        // The chip is reported by the game's process with the counts, and never kept before the renderer is up.
        val game = File("src/main/java/com/mw2/recomp/GameActivity.kt").readText()
        assertTrue(Regex("if \\(counts == 0\\) return[\\s\\S]*?prefs\\.gpuVendor = vendor").containsMatchIn(game))
        assertTrue(game.contains("val vendor = NativeBridge.nativeGpuVendor()"))
        val jni = File("../../runtime/android/jni.cpp").readText()
        assertTrue(jni.contains("MW2_NATIVE(jint, nativeGpuVendor)"))
        assertTrue(jni.contains("return vk::pipeline::Ready() ? jint(vk::pipeline::VendorId()) : 0;"))
        assertTrue(File("../../runtime/gpu/vulkan/pipeline.cpp").readText().contains("uint32_t vk::pipeline::VendorId() { return g.deviceProperties.vendorID; }"))
        // The run's switches come from the value as read, so a stored 4x starts World at War on a Mali at one sample.
        assertTrue(game.contains("AntiAliasing.switches(prefs.antiAliasing)"))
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
        assertTrue(game.contains("AntiAliasing.switches(prefs.antiAliasing)"))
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
