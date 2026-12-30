package com.mw2.recomp

import android.content.Context
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import java.io.File
import kotlin.concurrent.thread

/**
 * The settings where neither the launcher's process nor the game's can drop
 * what the other wrote: what put a player's settings back to their defaults
 * at the first start after an update.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class SettingsFileTest {
    @get:Rule
    val folder = TemporaryFolder()

    private val file get() = File(folder.root, "shared_prefs/mw2.xml")

    @Test
    fun theFileOfAnOlderVersionIsReadWhole() {
        val context: Context = RuntimeEnvironment.getApplication()
        val text = "a \"b\" & <c>\n\td 'é'"
        context.getSharedPreferences("older", Context.MODE_PRIVATE).edit()
            .putString("text", text).putInt("int", -3).putLong("long", 1L shl 40)
            .putFloat("float", 0.35f).putBoolean("yes", true).putBoolean("no", false).commit()
        val settings = SettingsFile(File(context.dataDir, "shared_prefs/older.xml"))
        val expected = mapOf("text" to text, "int" to -3, "long" to (1L shl 40), "float" to 0.35f, "yes" to true, "no" to false)
        assertEquals(expected, settings.all)
        // And as this class writes it.
        settings.edit().putInt("int", 4).commit()
        assertEquals(expected + ("int" to 4), SettingsFile(File(context.dataDir, "shared_prefs/older.xml")).all)
    }

    @Test
    fun aWriteFromTheOtherProcessKeepsWhatThisOneSet() {
        // Two processes' views of the file, both read before either wrote.
        val launcher = SettingsFile(file)
        val game = SettingsFile(file)
        assertTrue(launcher.all.isEmpty() && game.all.isEmpty())
        launcher.edit().putInt("preset", 1).apply()
        game.edit().putBoolean("help", true).apply()
        launcher.edit().putString("driver", "turnip").apply()
        val all = mapOf("preset" to 1, "help" to true, "driver" to "turnip")
        assertEquals(all, game.all)
        assertEquals(all, launcher.all)
        game.edit().remove("preset").apply()
        assertFalse(launcher.contains("preset"))
    }

    @Test
    fun writersAtOnceLoseNothing() {
        val names = (0 until 6).map { "key$it" }
        names.map { name -> thread { val own = SettingsFile(file); repeat(40) { own.edit().putInt(name, it).apply() } } }.forEach { it.join() }
        assertEquals(names.associateWith { 39 }, SettingsFile(file).all)
    }

    @Test
    fun theCopyAnInterruptedWriteLeftIsTaken() {
        SettingsFile(file).edit().putInt("preset", 1).commit()
        assertTrue(file.renameTo(File(file.path + ".bak")))
        assertEquals(1, SettingsFile(file).getInt("preset", 0))
    }

    @Test
    fun whatCouldNotBeWrittenIsKeptAndWrittenLater() {
        val settings = SettingsFile(file)
        // A file where the folder should be: nothing can be written.
        file.parentFile!!.writeText("")
        assertFalse(settings.edit().putInt("preset", 1).commit())
        assertEquals(1, settings.getInt("preset", 0))
        assertTrue(file.parentFile!!.delete())
        assertTrue(settings.edit().commit())
        assertEquals(1, SettingsFile(file).getInt("preset", 0))
    }
}
