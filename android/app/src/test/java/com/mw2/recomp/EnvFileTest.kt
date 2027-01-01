package com.mw2.recomp

import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** The `.env` as the runtime reads it (runtime/settings.cpp), and the small chip it decides when the setting is Auto. */
class EnvFileTest {

    @Test
    fun aLineIsANameAndAValue() {
        assertEquals("1", EnvFile.value(listOf("MW2_SMALL_GPU=1"), "MW2_SMALL_GPU"))
        assertEquals("0", EnvFile.value(listOf("MW2_A=1", "MW2_SMALL_GPU=0"), "MW2_SMALL_GPU"))
    }

    @Test
    fun carriageReturnsAndTrailingSpacesAreDropped() {
        assertEquals("1", EnvFile.value(listOf("MW2_SMALL_GPU=1\r"), "MW2_SMALL_GPU"))
        assertEquals("1", EnvFile.value(listOf("MW2_SMALL_GPU=1  \r"), "MW2_SMALL_GPU"))
    }

    @Test
    fun theFirstLineOfANameCounts() {
        assertEquals("0", EnvFile.value(listOf("MW2_SMALL_GPU=0", "MW2_SMALL_GPU=1"), "MW2_SMALL_GPU"))
    }

    @Test
    fun anEmptyValueAnotherNameAndOtherLinesAreNone() {
        assertNull(EnvFile.value(listOf("MW2_SMALL_GPU="), "MW2_SMALL_GPU"))
        assertNull(EnvFile.value(listOf("MW2_SMALL_GPU_X=1"), "MW2_SMALL_GPU"))
        assertNull(EnvFile.value(listOf("# MW2_SMALL_GPU=1", "SMALL_GPU=1", " MW2_SMALL_GPU=1", "MW2_SMALL_GPU"), "MW2_SMALL_GPU"))
        assertNull(EnvFile.value(emptyList(), "MW2_SMALL_GPU"))
    }

    @Test
    fun aFileThatIsNotThereIsNone() {
        assertNull(EnvFile.value(File("no/such/folder/.env"), "MW2_SMALL_GPU"))
        val file = File.createTempFile("env", ".env")
        try {
            file.writeText("MW2_SMALL_GPU=1\n")
            assertEquals("1", EnvFile.value(file, "MW2_SMALL_GPU"))
        } finally {
            file.delete()
        }
    }

    @Test
    fun aFileSavedWithAByteOrderMarkIsReadPastIt() {
        // An editor's "UTF-8 with BOM" puts EF BB BF before the first line;
        // the runtime reads the line past it (runtime/settings.cpp), and so
        // must the app, or the two disagree on the first line's setting.
        val file = File.createTempFile("env", ".env")
        try {
            file.writeBytes(byteArrayOf(0xEF.toByte(), 0xBB.toByte(), 0xBF.toByte()) + "MW2_SMALL_GPU=0\r\nMW2_A=1\r\n".toByteArray())
            assertEquals("0", EnvFile.value(file, "MW2_SMALL_GPU"))
            assertEquals("1", EnvFile.value(file, "MW2_A"))
        } finally {
            file.delete()
        }
        assertEquals("1", EnvFile.value(listOf("\uFEFFMW2_SMALL_GPU=1"), "MW2_SMALL_GPU"))
        // Only before the first line: elsewhere it is part of the line, as the runtime has it.
        assertNull(EnvFile.value(listOf("MW2_A=1", "\uFEFFMW2_SMALL_GPU=1"), "MW2_SMALL_GPU"))
    }

    @Test
    fun aDirectoryIsNotAFileToRead() {
        val folder = File(java.io.File(System.getProperty("java.io.tmpdir")), "env-folder-test")
        try {
            folder.mkdirs()
            assertNull(EnvFile.value(folder, "MW2_SMALL_GPU"))
        } finally {
            folder.delete()
        }
    }

    @Test
    fun theSettingIsBeforeTheEnvAndTheEnvBeforeTheChip() {
        // Settings 1 and 2 are the player's word whatever the .env and the chip say.
        for (env in listOf(null, "0", "1")) for (chip in listOf(false, true)) {
            assertTrue(EnvFile.smallChip(1, env, { chip }))
            assertFalse(EnvFile.smallChip(2, env, { chip }))
        }
        // Auto: a .env for it, as the runtime reads it (anything but "0" is on) ...
        assertTrue(EnvFile.smallChip(0, "1", { false }))
        assertTrue(EnvFile.smallChip(0, "yes", { false }))
        assertFalse(EnvFile.smallChip(0, "0", { true }))
        // ... else the chip's own size.
        assertTrue(EnvFile.smallChip(0, null, { true }))
        assertFalse(EnvFile.smallChip(0, null, { false }))
    }
}
