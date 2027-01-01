package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

/**
 * Settings, Graphics, "Screen" (docs/gameplay.md#picture-shape): what a run
 * is given, that 16:9 is the default and a title without the 4:3 mode is
 * never given it, that Ultrawide is the screen's shape at no more pixels
 * than 16:9, is asked for and never chosen, is offered by the one title that
 * takes it and leaves nothing behind for the next run, how Fill screen
 * shapes the surface, and that the Screen control's text is in every
 * language.
 *
 * The app is built once per game and a run's title is chosen at run time, so
 * where the run is given the switch is checked in the source, as
 * UnlockSwitchTest does: the line stands directly in its function, which this
 * source formats with eight spaces.
 */
class PictureShapeTest {

    private val sources = File("src/main/java/com/mw2/recomp")
    private val resources = File("src/main/res")

    private fun only(file: File, text: String): String {
        val lines = file.readLines().filter { it.contains(text) }
        assertEquals("${file.name}: lines with $text", 1, lines.size)
        return lines.single()
    }

    /** A run that is not an Ultrawide one: the frame and the scene are the runtime's own, or the player's. */
    private fun run(picture: String) = listOf("MW2_PICTURE_43" to picture, "MW2_RENDER" to null, "MW2_SCENE" to null)

    @Test
    fun fourThreeIsOneAndWideIsLeftUnset() {
        assertEquals(run("1"), PictureShape.forRun(PictureShape.FOUR_THREE, offered = true))
        // Empty is unset to the runtime (runtime/env.h): the 16:9 path as it always was.
        assertEquals(run(""), PictureShape.forRun(PictureShape.WIDE, offered = true))
    }

    @Test
    fun aTitleWithoutTheModeIsNeverGivenIt() {
        assertEquals(run(""), PictureShape.forRun(PictureShape.FOUR_THREE, offered = false))
        assertEquals(16f / 9f, PictureShape.surfaceAspect(PictureShape.FOUR_THREE, offered = false), 0f)
    }

    @Test
    fun ultrawideIsTheScreensShape() {
        // 20:9 and 21:9, either way up; a small chip's frame is 960 wide as at 16:9.
        assertEquals(1280 to 576, PictureShape.frame(2400, 1080, small = false))
        assertEquals(1280 to 576, PictureShape.frame(1080, 2400, small = false))
        assertEquals(1280 to 548, PictureShape.frame(2520, 1080, small = false))
        assertEquals(960 to 432, PictureShape.frame(2400, 1080, small = true))
        assertEquals(960 to 412, PictureShape.frame(2520, 1080, small = true))
        // No wider than 2.6:1, on any screen.
        assertEquals(1280 to 496, PictureShape.frame(5120, 1080, small = false))
        assertEquals(960 to 372, PictureShape.frame(5120, 1080, small = true))
        // The scene of the width the runtime draws at 16:9 on these chips, in the frame's shape.
        assertEquals(832 to 374, PictureShape.scene(1280 to 576, small = false, adreno6xx = true))
        assertEquals(832 to 356, PictureShape.scene(1280 to 548, small = false, adreno6xx = true))
        assertEquals(768 to 346, PictureShape.scene(960 to 432, small = true, adreno6xx = false))
        assertEquals(768 to 330, PictureShape.scene(960 to 412, small = true, adreno6xx = true))
        assertEquals(null, PictureShape.scene(1280 to 576, small = false, adreno6xx = false))
    }

    @Test
    fun ultrawideNeverDrawsMorePixelsThanSixteenByNine() {
        for (long in 1921..5200 step 13) for (small in listOf(false, true)) {
            val (wide, tall) = PictureShape.frame(long, 1080, small)
            val name = "${long}x1080 small=$small: ${wide}x$tall"
            // What render::FrameValid takes (runtime/render_size.cpp).
            assertTrue(name, wide % 16 == 0 && tall % 4 == 0 && tall in 360..800)
            assertTrue(name, wide.toFloat() / tall <= PictureShape.WIDEST)
            assertTrue(name, wide == (if (small) 960 else 1280) && tall <= wide * 9 / 16)
            for (adreno6xx in listOf(false, true)) {
                val (sceneWide, sceneTall) = PictureShape.scene(wide to tall, small, adreno6xx) ?: continue
                // What render::SceneValid takes, and no wider than the 16:9 scene of the chip.
                assertTrue(name, sceneWide % 16 == 0 && sceneTall % 2 == 0 && sceneWide >= 512 && sceneTall >= 300)
                assertTrue(name, sceneWide == (if (small) 768 else 832) && sceneTall <= tall)
                assertTrue(name, sceneTall <= (if (small) 432 else 480))
            }
        }
    }

    @Test
    fun anUltrawideRunIsGivenItsFrameAndEveryOtherRunNone() {
        val screen = 2400 to 1080
        assertEquals(
            listOf("MW2_PICTURE_43" to "", "MW2_RENDER" to "1280x576", "MW2_SCENE" to null),
            PictureShape.forRun(PictureShape.ULTRAWIDE, offered = true, screen = screen),
        )
        assertEquals(
            listOf("MW2_PICTURE_43" to "", "MW2_RENDER" to "1280x576", "MW2_SCENE" to "832x374"),
            PictureShape.forRun(PictureShape.ULTRAWIDE, offered = true, screen = screen, adreno6xx = true),
        )
        assertEquals(
            listOf("MW2_PICTURE_43" to "", "MW2_RENDER" to "960x432", "MW2_SCENE" to "768x346"),
            PictureShape.forRun(PictureShape.ULTRAWIDE, offered = true, screen = screen, small = true, adreno6xx = true),
        )
        // Both are always named, to be taken out of the environment, so the frame of an Ultrawide run does not outlive it.
        assertEquals(run(""), PictureShape.forRun(PictureShape.WIDE, offered = true, screen = screen, small = true))
        assertEquals(run("1"), PictureShape.forRun(PictureShape.FOUR_THREE, offered = true, screen = screen, adreno6xx = true))
        // A saved Ultrawide where it is not offered: a 16:9 screen, or a title without it.
        assertEquals(run(""), PictureShape.forRun(PictureShape.ULTRAWIDE, offered = true, screen = null))
        assertEquals(run(""), PictureShape.forRun(PictureShape.ULTRAWIDE, offered = false, screen = screen))
        assertEquals(PictureShape.WIDE, PictureShape.shapeOfRun(PictureShape.ULTRAWIDE, ultrawide = false))
        assertEquals(PictureShape.ULTRAWIDE, PictureShape.shapeOfRun(PictureShape.ULTRAWIDE, ultrawide = true))
        assertEquals(PictureShape.FOUR_THREE, PictureShape.shapeOfRun(PictureShape.FOUR_THREE, ultrawide = false))
        val activity = File(sources, "GameActivity.kt")
        assertTrue(only(activity, "PictureShape.shapeOfRun(").contains("(prefs.pictureShape, ultrawideScreen != null)"))
    }

    @Test
    fun ultrawideIsOfferedOnAScreenWiderThanSixteenByNine() {
        assertFalse(PictureShape.isUltrawideScreen(1920, 1080))
        assertFalse(PictureShape.isUltrawideScreen(1080, 1920))
        assertFalse(PictureShape.isUltrawideScreen(1280, 720))
        assertFalse(PictureShape.isUltrawideScreen(1920, 1200))
        assertFalse(PictureShape.isUltrawideScreen(1024, 768))
        // 16:9 but for a row of rounding.
        assertFalse(PictureShape.isUltrawideScreen(1920, 1078))
        assertFalse(PictureShape.isUltrawideScreen(0, 0))
        assertTrue(PictureShape.isUltrawideScreen(2160, 1080))
        assertTrue(PictureShape.isUltrawideScreen(2400, 1080))
        assertTrue(PictureShape.isUltrawideScreen(1080, 2400))
        assertTrue(PictureShape.isUltrawideScreen(2520, 1080))
    }

    @Test
    fun ultrawideIsTheLastStopAndShownOnlyWhereItIsOffered() {
        assertEquals(2, PictureShape.screenStops(shapes = false, ultrawide = false))
        assertEquals(2, PictureShape.screenStops(shapes = false, ultrawide = true))
        assertEquals(4, PictureShape.screenStops(shapes = true, ultrawide = false))
        assertEquals(5, PictureShape.screenStops(shapes = true, ultrawide = true))
        // The four stops there were keep their numbers and their meaning.
        for (mode in 0..3) {
            assertEquals(mode / 2, PictureShape.screenShape(mode))
            assertEquals(mode % 2 == 1, PictureShape.screenFill(mode))
            assertEquals(mode, PictureShape.screenMode(PictureShape.screenShape(mode), PictureShape.screenFill(mode)))
        }
        assertEquals(PictureShape.ULTRAWIDE, PictureShape.screenShape(PictureShape.SCREEN_ULTRAWIDE))
        assertFalse(PictureShape.screenFill(PictureShape.SCREEN_ULTRAWIDE))
        assertEquals(PictureShape.SCREEN_ULTRAWIDE, PictureShape.screenMode(PictureShape.ULTRAWIDE, fill = false))
        assertEquals(PictureShape.SCREEN_ULTRAWIDE, PictureShape.screenMode(PictureShape.ULTRAWIDE, fill = true))
        // A saved Ultrawide read on a 16:9 screen is shown as the default, and so is any stop a control lacks.
        assertEquals(PictureShape.SCREEN_WIDE_FIT, PictureShape.shownMode(PictureShape.SCREEN_ULTRAWIDE, 4))
        assertEquals(PictureShape.SCREEN_ULTRAWIDE, PictureShape.shownMode(PictureShape.SCREEN_ULTRAWIDE, 5))
        assertEquals(PictureShape.SCREEN_WIDE_FIT, PictureShape.shownMode(PictureShape.SCREEN_4_3_FIT, 2))
        assertEquals(PictureShape.SCREEN_4_3_FILL, PictureShape.shownMode(PictureShape.SCREEN_4_3_FILL, 4))
    }

    @Test
    fun onlyTheTitlesThatTakeAFrameOfAnotherShapeOfferUltrawide() {
        // render::Frame (runtime/render_size.cpp) gives a frame that is not 16:9 to a title with
        // T_R_SetVidConfig alone: Modern Warfare 2's and 3's, in runtime/title.h. A title that gains the hook
        // can be offered Ultrawide once it has been looked at (Title.hasUltrawide).
        val headers = File("../../runtime").walkTopDown().filter { it.isFile && it.extension == "h" }.toList()
        assertTrue("the runtime's headers", headers.any { it.name == "title.h" })
        val hooked = headers.filter { file -> file.readLines().any { it.startsWith("#define T_R_SetVidConfig ") } }
        assertEquals(listOf("title.h"), hooked.map { it.name })
        assertEquals("val hasUltrawide: Boolean = isMw2 || isMw3", only(File(sources, "Title.kt"), "val hasUltrawide").trim())
    }

    @Test
    fun fillScreenStretchesThePicturesOwnShape() {
        assertEquals(16f / 9f, PictureShape.surfaceAspect(PictureShape.WIDE, offered = true), 0f)
        assertEquals(4f / 3f, PictureShape.surfaceAspect(PictureShape.FOUR_THREE, offered = true), 0f)
        // An Ultrawide run's picture is the screen's shape already: Fill screen does not stretch it.
        val width = only(File(sources, "GameActivity.kt"), "val width = if (prefs.fillScreen")
        assertTrue(width, width.contains("if (prefs.fillScreen && pictureShapeOfRun != PictureShape.ULTRAWIDE) "))
    }

    @Test
    fun sixteenByNineIsTheDefault() {
        assertEquals(0, PictureShape.WIDE)
        val prefs = File(sources, "Prefs.kt").readText()
        val getter = Regex("""var pictureShape: Int\s+get\(\) = if \(!Title\.hasPictureShape\) PictureShape\.WIDE\s+else store\.getInt\(KEY_PICTURE_SHAPE, (\S+?)\)""")
        assertEquals("PictureShape.WIDE", getter.find(prefs)?.groupValues?.get(1))
    }

    @Test
    fun theRunIsGivenTheSwitchWhateverTheTitle() {
        val activity = File(sources, "GameActivity.kt")
        val line = only(activity, "PictureShape.forRun(")
        assertEquals("under no condition on the title", 8, line.length - line.trimStart().length)
        // The screen that offers Ultrawide and the size of the chip are the run's own, not a constant.
        assertTrue(line, line.contains("(prefs.pictureShape, Title.hasPictureShape, ultrawideScreen, smallChip, adreno6xx)"))
        // The size of the chip is the setting's, else the .env's MW2_SMALL_GPU, else the chip's (EnvFileTest).
        assertTrue(File(sources, "GameActivity.kt").readText().contains("""EnvFile.value(File(title.home(File(prefs.gameDirectory)), ".env"), "MW2_SMALL_GPU")"""))
        // Nothing else writes the switch its own way.
        val others = sources.listFiles().orEmpty().filter { it.name != "PictureShape.kt" }
            .flatMap { it.readLines() }.filter { it.contains("\"MW2_PICTURE_43\"") }
        assertTrue(others.toString(), others.isEmpty())
    }

    @Test
    fun aRunWithoutAFrameLeavesThePlayersOwnInTheEnvFile() {
        // settings::Load skips a line of the .env whose name the process has, even empty: a frame or a
        // scene set empty would hide the player's own MW2_RENDER and MW2_SCENE, which counted before
        // Ultrawide. They are null, and the app takes a null name out of the environment.
        for (choice in listOf(PictureShape.WIDE, PictureShape.FOUR_THREE, PictureShape.ULTRAWIDE)) {
            for (screen in listOf(null, 2400 to 1080)) {
                val offered = screen == null || choice != PictureShape.ULTRAWIDE
                val given = PictureShape.forRun(choice, offered, screen, small = true, adreno6xx = true)
                assertEquals(listOf("MW2_PICTURE_43", "MW2_RENDER", "MW2_SCENE"), given.map { it.first })
                assertNull("$choice on $screen", given[1].second)
                assertNull("$choice on $screen", given[2].second)
            }
        }
        val loader = File("../../runtime/settings.cpp").readText()
        assertTrue("the rule this rests on", loader.contains("if (std::getenv(name.c_str())) continue;"))
        val activity = File(sources, "GameActivity.kt").readLines()
        val given = activity.indexOfFirst { it.contains("PictureShape.forRun(") }
        assertEquals(
            "if (value != null) NativeBridge.nativeSetOption(name, value) else android.system.Os.unsetenv(name)",
            activity[given + 2].trim(),
        )
    }

    @Test
    fun theTextIsInEveryLanguage() {
        val languages = resources.listFiles { file -> file.name.startsWith("values-") && File(file, "strings.xml").isFile }
            .orEmpty().sortedBy { it.name }
        assertEquals(languages.map { it.name }.toString(), 13, languages.size)
        val english = File(resources, "values/strings.xml").readText()
        val names = listOf(
            "screen", "screen_wide_fit", "screen_wide_fill", "screen_4_3_fit", "screen_4_3_fill",
            "screen_hint", "screen_ultrawide", "screen_ultrawide_hint", "menu_screen",
        )
        for (name in names) {
            val entry = Regex("""<string name="$name"([^>]*)>([^<]+)</string>""")
            val found = entry.find(english)
            assertTrue(name, found != null)
            if (found!!.groupValues[1].contains("translatable=\"false\"")) continue
            val original = found.groupValues[2]
            for (language in languages) {
                val text = entry.find(File(language, "strings.xml").readText())?.groupValues?.get(2)
                assertTrue("${language.name}: $name", !text.isNullOrBlank())
                assertFalse("${language.name}: $name is the English", text == original)
            }
        }
        // The title takes its value after ": " (SettingsActivity.colorValues), and the ratios are not translated.
        assertTrue(english.contains("<string name=\"screen\">Screen: %1\$s</string>"))
        for ((name, ratio) in listOf("screen_wide_fit" to "16:9", "screen_wide_fill" to "16:9", "screen_4_3_fit" to "4:3", "screen_4_3_fill" to "4:3")) {
            val entry = Regex("""<string name="$name">([^<]+)</string>""")
            for (language in languages) {
                val text = entry.find(File(language, "strings.xml").readText())?.groupValues?.get(1)
                assertTrue("${language.name}: $name starts with $ratio", text != null && text.startsWith(ratio))
            }
        }
    }
}
