package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

/**
 * Add DLC's space check (Dlc.add): a package whose copy the system ended
 * mid-way left "<name>.part" in the dlc folder. The next try writes over that
 * very file, so it must not be refused for the space the broken copy holds.
 */
class DlcRoomTest {
    @get:Rule
    val folder = TemporaryFolder()

    @Test
    fun aPartialCopyOfTheSamePackageIsRoomForIt() {
        val target = File(folder.root, "map_pack_1")
        File(target.path + ".part").writeBytes(ByteArray(700))
        assertEquals(1700L, Dlc.room(1000, listOf(target)))
    }

    @Test
    fun aWholeFileUnderTheNameIsNotRoom() {
        // The file already there stays until the new copy is whole: both are on disk at once.
        val target = File(folder.root, "map_pack_1").apply { writeBytes(ByteArray(500)) }
        assertEquals(1000L, Dlc.room(1000, listOf(target)))
    }

    @Test
    fun theFreeSpaceAloneWhenNothingWasLeft() {
        assertEquals(1000L, Dlc.room(1000, listOf(File(folder.root, "a"), File(folder.root, "b"))))
    }

    @Test
    fun aPartialIsCountedOnceForTwoSourcesOfOneName() {
        // Two chosen files of one name are copied one after the other over the same ".part".
        val target = File(folder.root, "map_pack_1")
        File(target.path + ".part").writeBytes(ByteArray(700))
        assertEquals(1700L, Dlc.room(1000, listOf(target, File(folder.root, "map_pack_1"))))
    }

    @Test
    fun aPackageOfUnknownSizeCountsWhatItsHeaderSays() {
        // A folder from a provider that gives no size (0): the package's
        // own header says how long it is, and that is what the copy writes.
        assertEquals(1_500_000_000L, Dlc.needed(listOf(0L to 1_500_000_000L)))
    }

    @Test
    fun theSizeTheProviderGaveIsKept() {
        assertEquals(2300L, Dlc.needed(listOf(1000L to 900L, 1300L to 1300L)))
    }
}
