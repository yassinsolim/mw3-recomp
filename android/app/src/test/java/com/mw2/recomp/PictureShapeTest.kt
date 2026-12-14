package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

/**
 * Settings, Graphics, "Screen" (docs/gameplay.md#picture-shape): what a run
 * is given, that 16:9 is the default and a title without the 4:3 mode is
 * never given it, how Fill screen shapes the surface, and that the Screen
 * control's text is in every language.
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

    @Test
    fun fourThreeIsOneAndWideIsLeftUnset() {
        assertEquals(listOf("MW2_PICTURE_43" to "1"), PictureShape.forRun(PictureShape.FOUR_THREE, offered = true))
        // Empty is unset to the runtime (runtime/env.h): the 16:9 path as it always was.
        assertEquals(listOf("MW2_PICTURE_43" to ""), PictureShape.forRun(PictureShape.WIDE, offered = true))
    }

    @Test
    fun aTitleWithoutTheModeIsNeverGivenIt() {
        assertEquals(listOf("MW2_PICTURE_43" to ""), PictureShape.forRun(PictureShape.FOUR_THREE, offered = false))
        assertEquals(16f / 9f, PictureShape.surfaceAspect(PictureShape.FOUR_THREE, offered = false), 0f)
    }

    @Test
    fun fillScreenStretchesThePicturesOwnShape() {
        assertEquals(16f / 9f, PictureShape.surfaceAspect(PictureShape.WIDE, offered = true), 0f)
        assertEquals(4f / 3f, PictureShape.surfaceAspect(PictureShape.FOUR_THREE, offered = true), 0f)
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
        assertTrue(line, line.contains("prefs.pictureShape, Title.hasPictureShape"))
        // Nothing else writes the switch its own way.
        val others = sources.listFiles().orEmpty().filter { it.name != "PictureShape.kt" }
            .flatMap { it.readLines() }.filter { it.contains("\"MW2_PICTURE_43\"") }
        assertTrue(others.toString(), others.isEmpty())
    }

    @Test
    fun theTextIsInEveryLanguage() {
        val languages = resources.listFiles { file -> file.name.startsWith("values-") && File(file, "strings.xml").isFile }
            .orEmpty().sortedBy { it.name }
        assertEquals(languages.map { it.name }.toString(), 13, languages.size)
        val english = File(resources, "values/strings.xml").readText()
        val names = listOf(
            "screen", "screen_wide_fit", "screen_wide_fill", "screen_4_3_fit", "screen_4_3_fill",
            "screen_hint", "menu_screen",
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
