package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.ByteArrayInputStream
import java.io.File
import java.io.IOException
import java.io.InputStream

/**
 * The copy of a cloud document into the import folder (ImportCopy): while it
 * runs, and after a process that ended mid-copy, no file of the copy's own
 * name holds part of a disc, and what such a process left is cleared and
 * counted as space a new try has; a file already there is kept until the
 * new copy is whole, and a running copy's partial file is never cleared.
 */
class ImportCopyTest {
    @get:Rule
    val folder = TemporaryFolder()

    private val bytes = ByteArray(3 * (1 shl 20) + 123) { (it * 31).toByte() }

    /** A stream that, at each read after the first, notes whether the copy's own name is there. */
    private class Watching(data: ByteArray, val destination: File) : InputStream() {
        private val inner = ByteArrayInputStream(data)
        private var reads = 0
        var seenUnderName = false
        override fun read(): Int = inner.read()
        override fun read(b: ByteArray, off: Int, len: Int): Int {
            if (reads++ > 0 && destination.exists()) seenUnderName = true
            return inner.read(b, off, len)
        }
    }

    @Test
    fun aCopyInProgressIsNotUnderItsOwnName() {
        // What a process ended by the system mid-copy leaves is what is on disk at that moment.
        val destination = File(folder.root, "disc.iso")
        val input = Watching(bytes, destination)
        val result = ImportCopy.copy(input, destination, bytes.size.toLong(), { true })
        assertTrue(result is ImportCopy.Result.Done)
        assertFalse("a partly written copy lay under the disc's own name", input.seenUnderName)
    }

    @Test
    fun aWholeCopyTakesItsName() {
        val destination = File(folder.root, "disc.iso")
        val result = ImportCopy.copy(ByteArrayInputStream(bytes), destination, bytes.size.toLong(), { true })
        assertTrue(result is ImportCopy.Result.Done)
        assertTrue(destination.readBytes().contentEquals(bytes))
        assertFalse(ImportCopy.partial(destination).exists())
    }

    @Test
    fun aShortCopyLeavesNothing() {
        val destination = File(folder.root, "disc.iso")
        val result = ImportCopy.copy(ByteArrayInputStream(bytes), destination, bytes.size + 10L, { true })
        assertTrue(result is ImportCopy.Result.Short)
        assertFalse(destination.exists())
        assertFalse(ImportCopy.partial(destination).exists())
    }

    @Test
    fun aFailedReadLeavesNothing() {
        val destination = File(folder.root, "disc.iso")
        val failing = object : InputStream() {
            var reads = 0
            override fun read(): Int = throw IOException("gone")
            override fun read(b: ByteArray, off: Int, len: Int): Int {
                if (reads++ > 0) throw IOException("permission revoked")
                return len
            }
        }
        val result = ImportCopy.copy(failing, destination, 0, { true })
        assertTrue(result is ImportCopy.Result.Failed)
        assertFalse(destination.exists())
        assertFalse(ImportCopy.partial(destination).exists())
    }

    @Test
    fun partialsLeftByAnEndedProcessAreCleared() {
        val left = ImportCopy.partial(File(folder.root, "disc.iso")).apply { parentFile!!.mkdirs(); writeBytes(ByteArray(100)) }
        val kept = File(folder.root, "install.iso").apply { writeBytes(ByteArray(10)) }
        // A document the player imported is never taken for a partial copy, whatever its name.
        val namedLikeOne = File(folder.root, "disc.iso.part").apply { writeBytes(ByteArray(10)) }
        ImportCopy.clearPartials(folder.root)
        assertFalse("a partial copy of an ended process stayed", left.exists())
        assertTrue(kept.exists())
        assertTrue(namedLikeOne.exists())
    }

    @Test
    fun aCopyRunningIsNotCleared() {
        // Another screen's import, or one still stopping, has its partial file in the same folder.
        val destination = File(folder.root, "disc.iso")
        var cleared = false
        val stream = object : InputStream() {
            var reads = 0
            override fun read(): Int = -1
            override fun read(b: ByteArray, off: Int, len: Int): Int {
                if (reads++ == 1) {
                    ImportCopy.clearPartials(folder.root)
                    cleared = !ImportCopy.partial(destination).exists()
                }
                return if (reads > 3) -1 else len
            }
        }
        assertTrue(ImportCopy.copy(stream, destination, 0, { true }) is ImportCopy.Result.Done)
        assertFalse("the partial file of a running copy was removed", cleared)
    }

    @Test
    fun aSecondCopyToTheSameNameTouchesNothing() {
        val destination = File(folder.root, "disc.iso")
        var second: ImportCopy.Result? = null
        val stream = object : InputStream() {
            var reads = 0
            override fun read(): Int = -1
            override fun read(b: ByteArray, off: Int, len: Int): Int {
                if (reads++ == 1) second = ImportCopy.copy(ByteArrayInputStream(ByteArray(4)), destination, 4, { true })
                return if (reads > 3) -1 else len
            }
        }
        assertTrue(ImportCopy.copy(stream, destination, 3L * (1 shl 20), { true }) is ImportCopy.Result.Done)
        assertTrue(second is ImportCopy.Result.Failed)
        assertEquals(3L * (1 shl 20), destination.length())
    }

    @Test
    fun aFileAlreadyThereStaysUntilTheCopyIsWhole() {
        val destination = File(folder.root, "disc.iso").apply { writeBytes(ByteArray(100) { 7 }) }
        val result = ImportCopy.copy(ByteArrayInputStream(bytes), destination, bytes.size + 10L, { true })
        assertTrue(result is ImportCopy.Result.Short)
        assertEquals("a good file was lost to a copy that broke", 100L, destination.length())
        assertTrue(ImportCopy.copy(ByteArrayInputStream(bytes), destination, bytes.size.toLong(), { true }) is ImportCopy.Result.Done)
        assertTrue(destination.readBytes().contentEquals(bytes))
    }

    @Test
    fun theSpaceOfAPartialCopyIsRoomForIt() {
        // A try after a copy that broke must not be refused for the space the broken copy holds.
        val destination = File(folder.root, "disc.iso").apply { writeBytes(ByteArray(100)) }
        ImportCopy.partial(destination).apply { parentFile!!.mkdirs() }.writeBytes(ByteArray(50))
        // The file under the name stays until the copy is whole: both are on the drive at once.
        assertEquals(60L, ImportCopy.room(10, destination))
        assertEquals(10L, ImportCopy.room(10, File(folder.root, "other.iso")))
    }
}
