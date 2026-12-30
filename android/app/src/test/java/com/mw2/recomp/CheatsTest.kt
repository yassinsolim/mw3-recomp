package com.mw2.recomp

import java.io.File
import java.util.zip.CRC32
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

/** Modern Warfare 2's stat cheats on made-up saves: what they change, what they leave alone and what they say. */
class CheatsTest {
    @get:Rule
    val folder = TemporaryFolder()

    private val saves: File get() = File(folder.root, "saves")

    private fun put32(b: ByteArray, at: Int, v: Int) {
        for (i in 0 until 4) b[at + i] = (v ushr (8 * i)).toByte()
    }

    private fun get32(b: ByteArray, at: Int): Int =
        (0 until 4).fold(0) { v, i -> v or ((b[at + i].toInt() and 255) shl (8 * i)) }

    /** The online service's layout: the checksum, then the buffer. */
    private fun stats(version: Int = MpCheatsData.VERSION): ByteArray = ByteArray(MpCheatsData.FILE_SIZE).also {
        put32(it, 4, version)
        put32(it, 8, MpCheatsData.FORMAT)
    }

    private fun save(path: String, bytes: ByteArray): File =
        File(saves, path).apply { parentFile!!.mkdirs(); writeBytes(bytes) }

    @Test
    fun withNoStatsSavedItSaysSoAndMakesNothing() {
        assertThrows(Cheats.NoStatsYet::class.java) { Cheats.maxRank(saves) }
        assertFalse(saves.exists())
        save("online/user/0009/other", stats())
        assertThrows(Cheats.NoStatsYet::class.java) { Cheats.unlockEverything(saves) }
    }

    @Test
    fun statsOfAnotherVersionAreLeftAloneAndAreNotCalledMissing() {
        val other = stats(version = 154)
        val file = save("online/user/0009/mpdata", other)
        val short = save("online/user/0010/mpdata", ByteArray(100))
        assertThrows(IllegalStateException::class.java) { Cheats.maxRank(saves) }
        assertArrayEquals(other, file.readBytes())
        assertEquals(100L, short.length())
    }

    @Test
    fun bothCopiesOfAProfileAreChangedWithTheirChecksums() {
        val online = save("online/user/0009/mpdata", stats())
        // The offline package's: four bytes before and one after.
        val offline = save("mpdata_0009/mpdata", ByteArray(4) + stats() + ByteArray(1))
        assertEquals(2, Cheats.maxRank(saves))
        for ((file, lead) in listOf(online to 0, offline to 4)) {
            val bytes = file.readBytes()
            assertEquals(MpCheatsData.MAX_EXP, get32(bytes, lead + 4 + MpCheatsData.EXP))
            val crc = CRC32().apply { update(bytes, lead + 4, MpCheatsData.FILE_SIZE - 4) }.value
            val kept = (0 until 4).fold(0L) { v, i -> (v shl 8) or (bytes[lead + i].toLong() and 255) }
            assertEquals(crc, kept)
        }
    }

    @Test
    fun theBackupStaysTheFirstVersion() {
        val first = stats()
        save("mpdata_0009/mpdata_0009", first)
        assertEquals(1, Cheats.prestigeUp(saves))
        assertEquals("the backup is not a stats file to change", 1, Cheats.prestigeUp(saves))
        val bytes = File(saves, "mpdata_0009/mpdata_0009").readBytes()
        assertEquals(2, get32(bytes, 4 + MpCheatsData.PRESTIGE))
        assertArrayEquals(first, File(saves, "mpdata_0009/mpdata_0009.backup").readBytes())
        assertTrue(File(saves, "mpdata_0009").list()!!.toSet() == setOf("mpdata_0009", "mpdata_0009.backup"))
    }
}
