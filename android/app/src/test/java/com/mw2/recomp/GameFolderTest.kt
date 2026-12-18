package com.mw2.recomp

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

/**
 * The game folder made from the Java side before the runtime's installer is
 * asked to write into it (C0592): a folder whose parents are gone is made, one
 * that is there stays, and a path that cannot be a folder says so instead of
 * leaving a later StatFs or the runtime to fail on it.
 */
class GameFolderTest {
    @get:Rule
    val folder = TemporaryFolder()

    @Test
    fun aFolderWhoseParentsAreGoneIsMade() {
        val game = File(folder.root, "Android/data/com.example/files/game")
        assertFalse(game.exists())
        assertTrue(GameFolder.make(game))
        assertTrue(game.isDirectory)
    }

    @Test
    fun aFolderThatIsThereStaysWithItsFiles() {
        val game = folder.newFolder("game")
        val kept = File(game, "default.xex").apply { writeText("kept") }
        assertTrue(GameFolder.make(game))
        assertTrue(kept.isFile)
    }

    @Test
    fun aFileInThePlaceOfTheFolderIsNotAFolder() {
        val file = folder.newFile("game")
        assertFalse(GameFolder.make(file))
    }

    @Test
    fun aFileInThePlaceOfAParentIsNotAFolderEither() {
        val parent = folder.newFile("files")
        assertFalse(GameFolder.make(File(parent, "game")))
    }
}
