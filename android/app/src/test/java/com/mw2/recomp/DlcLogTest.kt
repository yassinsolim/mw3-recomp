package com.mw2.recomp

import android.content.Context
import android.net.Uri
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import java.io.File
import java.io.FileNotFoundException
import java.io.InputStream
import java.security.MessageDigest

/**
 * Add DLC over packages made here (Dlc.add): which are kept, what is said of
 * the others, and that Dlc.LOG has the check that refused each with its values
 * and nothing of the player's (a folder, a file's own name).
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class DlcLogTest {
    @get:Rule
    val temporary = TemporaryFolder()

    private val context: Context get() = RuntimeEnvironment.getApplication()
    private val block = 0x1000
    private val vengeance = "F56FA9BEE7E5DEE624BD7BAE7206A75D230081CF41"

    @Before
    fun anEmptyFolder() {
        Prefs(context).gameDirectory = File(temporary.root, "game").path
        Dlc.clearLog(context)
    }

    private fun put(data: ByteArray, at: Int, value: Int) {
        for (i in 0 until 4) data[at + i] = (value shr (24 - 8 * i)).toByte()
    }

    private fun sha1(data: ByteArray, from: Int, length: Int): ByteArray =
        MessageDigest.getInstance("SHA-1").apply { update(data, from, length) }.digest()

    /** A pack of this app's own game, three blocks long. */
    private fun pack(): ByteArray {
        val data = ByteArray(PackageCheck.offset(2).toInt() + block)
        "LIVE".toByteArray().copyInto(data)
        put(data, 0x340, 0xAD0E)
        put(data, 0x344, 2)
        put(data, 0x360, Title.titleId.toInt())
        put(data, 0x395, 3)
        "Vengeance".toByteArray(Charsets.UTF_16BE).copyInto(data, 0x411)
        for (number in 0 until 3) {
            val at = PackageCheck.offset(number).toInt()
            data.fill((number + 1).toByte(), at, at + block)
            sha1(data, at, block).copyInto(data, PackageCheck.offset(0).toInt() - block + number * 0x18)
        }
        sha1(data, 0x344, PackageCheck.HEADER - 0x344).copyInto(data, 0x32C)
        return data
    }

    private fun changed(at: Int) = pack().also { it[at] = (it[at] + 1).toByte() }

    private fun add(name: String, size: Int, keepDamaged: Boolean = false, open: () -> InputStream): Dlc.Added {
        val uri = Uri.parse("content://documents/Someone/$name")
        shadowOf(context.contentResolver).registerInputStreamSupplier(uri) { open() }
        return Dlc.add(context, listOf(Dlc.Source(uri, name, size.toLong())), { _, _ -> }, { false }, keepDamaged)
    }

    private fun add(name: String, data: ByteArray, keepDamaged: Boolean = false) = add(name, data.size, keepDamaged) { data.inputStream() }

    /** The header's own hash made again, after [change]. */
    private fun resealed(data: ByteArray, change: (ByteArray) -> Unit): ByteArray {
        change(data)
        sha1(data, 0x344, PackageCheck.HEADER - 0x344).copyInto(data, 0x32C)
        return data
    }

    private fun log() = File(context.filesDir, Dlc.LOG).takeIf { it.exists() }?.readText().orEmpty()

    @Test
    fun aWholePackIsKept() {
        val data = pack()
        val added = add(vengeance, data)
        assertEquals(listOf("Vengeance"), added.copied)
        assertEquals(emptyList<String>(), added.refused)
        assertArrayEquals(data, File(Dlc.folder(context), vengeance).readBytes())
        assertFalse(log(), "check failed" in log())
        assertTrue(log(), "add: 1 files chosen: 1 kept, 0 already there, 0 refused, 0 no packages" in log())
    }

    @Test
    fun aChangedHeaderIsRefusedWithBothItsHashes() {
        val added = add(vengeance, changed(0x420))
        assertEquals(1, added.refused.size)
        assertTrue(added.refused[0], "header" in added.refused[0])
        assertTrue(log(), "add: refused \"" in log() && "($vengeance): check failed: header hash (LIVE, header size 0xAD0E, header SHA-1 stored " in log())
        assertFalse(File(Dlc.folder(context), vengeance).exists())
    }

    @Test
    fun aChangedBlockIsRefusedAsOneAndNotAsAHeader() {
        val added = add(vengeance, changed(PackageCheck.offset(1).toInt()))
        assertEquals(1, added.refused.size)
        assertEquals(context.getString(R.string.dlc_check_block_source, "Vengeance"), added.refused[0])
        assertTrue(log(), "check failed: block hash (1 of 3 blocks" in log() && "the first is block 1 at 0xD000" in log())
        assertEquals(0, Dlc.folder(context).listFiles().orEmpty().size)
    }

    @Test
    fun aPackWithAChangedBlockIsAddedWhenThePlayerSaysSoAndStaysMarked() {
        val data = changed(PackageCheck.offset(1).toInt())
        val target = File(Dlc.folder(context), vengeance)
        val first = add(vengeance, data)
        assertEquals(listOf("Vengeance"), first.damaged.map { it.name })
        assertFalse(target.exists())

        val again = Dlc.add(context, first.damaged.map { it.source }, { _, _ -> }, { false }, keepDamaged = true)
        assertEquals(listOf("Vengeance"), again.copied)
        assertEquals(emptyList<String>(), again.refused)
        assertEquals(0, again.damaged.size)
        assertArrayEquals(data, target.readBytes())
        assertTrue(log(), "add: kept \"Vengeance\" ($vengeance) though it is damaged or modified, as the player chose" in log())
        assertTrue(log(), "check failed: block hash (1 of 3 blocks" in log().substringAfter("add: kept"))
        // Listed for the game, and still said to be damaged.
        assertEquals(listOf("Vengeance"), Dlc.installed(context).map { it.header.name })
        assertEquals(listOf(context.getString(R.string.dlc_check_block, "Vengeance")), Dlc.refused(context))

        // A whole copy takes its place, and is said to.
        val whole = add(vengeance, pack())
        assertEquals(listOf("Vengeance"), whole.repaired)
        assertEquals(emptyList<String>(), Dlc.refused(context))
    }

    /** What the game would refuse, or what is no more than a part of a pack, is not to be had by asking twice. */
    @Test
    fun nothingButAChangedBlockCanBeAddedAnyway() {
        val second = PackageCheck.offset(1).toInt()
        val packs = mapOf(
            "a changed header" to changed(0x420),
            "a block that never arrived" to pack().also { it.fill(0, second, second + block) },
            "a file cut short" to pack().let { it.copyOf(it.size - 1) },
            "another game's" to resealed(changed(second)) { put(it, 0x360, 0x41560000) },
            "a console-signed one" to changed(second).also { "CON ".toByteArray().copyInto(it) },
            "a file table past the end" to resealed(changed(second)) { it[0x37C] = 1; it[0x37E] = 9 },
            "a title update" to resealed(changed(second)) { put(it, 0x344, 0x000B0000) },
        )
        for ((what, data) in packs) for (keepDamaged in listOf(false, true)) {
            val added = add(vengeance, data, keepDamaged)
            assertEquals(what, 0, added.copied.size)
            assertEquals(what, 0, added.damaged.size)
            assertEquals(what, 0, Dlc.folder(context).listFiles().orEmpty().size)
        }
    }

    @Test
    fun aFileThatCannotBeOpenedSaysTheErrorAndNothingOfThePlayers() {
        add("My own name.bin", 10) { throw FileNotFoundException("/storage/emulated/0/Someone/x: open failed: EACCES (Permission denied)") }
        assertTrue(log(), "a file not named as a console names it: check failed: reading the file (FileNotFoundException EACCES" in log())
        assertFalse(log(), "Someone" in log() || "My own name" in log() || "storage" in log())
    }

    @Test
    fun theLogIsAPartOfWhatShareSends() {
        add(vengeance, changed(0x420))
        val shared = LogSummary.whole(context, "")
        assertTrue("===== dlc.log =====" in shared && "check failed: header hash" in shared)
    }

    @Test
    fun aFileInTheFolderIsWrittenDownOnceAndAgainAfterClearLogs() {
        val file = File(Dlc.folder(context).apply { mkdirs() }, vengeance)
        file.writeBytes(changed(0x420))
        fun lines() = log().lines().count { "in the dlc folder, refused" in it }
        assertTrue(Dlc.describe(context), "refused: 1 (why is in dlc.log)" in Dlc.describe(context))
        Dlc.refused(context)
        assertEquals(log(), 1, lines())
        // Another start of the app: the record has the line, the process does not know it.
        val kept = log()
        Dlc.clearLog(context)
        assertEquals("", log())
        File(context.filesDir, Dlc.LOG).writeText(kept)
        Dlc.describe(context)
        assertEquals(kept, log())
        Dlc.clearLog(context)
        Dlc.describe(context)
        assertEquals(log(), 1, lines())
    }

    @Test
    fun theLogIsCutBackAndKeepsItsNewestLines() {
        repeat(80) { add(vengeance, changed(0x420)) }
        val file = File(context.filesDir, Dlc.LOG)
        assertTrue("${file.length()}", file.length() in Dlc.LOG_MOST / 2..2L * Dlc.LOG_MOST + 1_000)
        assertTrue(log(), log().lines().dropLast(1).all { " dlc: add: " in it })
        assertTrue(log(), log().trimEnd().endsWith("1 refused, 0 no packages"))
    }
}
