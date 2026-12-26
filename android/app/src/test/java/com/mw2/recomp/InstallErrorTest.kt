package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

/**
 * What the install screen says when the runtime's installer returns without
 * finishing (InstallError). CANCEL on a copy of the game's files makes the
 * installer return its one word "cancelled"; the screen put it after "The
 * install did not finish:", and the sentence written for it (install_cancelled,
 * what was copied is kept) never showed. A real failure keeps its own text.
 */
class InstallErrorTest {
    private val cancelledText = "Cancelled. What was copied is kept."

    private fun said(error: String) =
        InstallError.said(error, { cancelledText }, { "The install did not finish:\n$it" })

    @Test
    fun aCancelledInstallSaysWhatIsKept() {
        assertEquals(cancelledText, said("cancelled"))
    }

    @Test
    fun aFailureKeepsItsOwnText() {
        assertEquals("The install did not finish:\nCannot write /x (disk full?).", said("Cannot write /x (disk full?)."))
        assertEquals("The install did not finish:\nCould not read a.ff from b.", said("Could not read a.ff from b."))
    }

    @Test
    fun onlyTheInstallersWordIsACancel() {
        assertTrue(InstallError.isCancelled("cancelled"))
        assertFalse(InstallError.isCancelled(null))
        assertFalse(InstallError.isCancelled(""))
        assertFalse(InstallError.isCancelled("Cancelled"))
        assertFalse(InstallError.isCancelled("The install was cancelled by the disc"))
    }

    /** The word is the one install.cpp returns: if one changes alone, CANCEL shows the generic failure again. */
    @Test
    fun theWordIsTheOneTheInstallerReturns() {
        val source = generateSequence(File("").absoluteFile) { it.parentFile }
            .map { File(it, "runtime/install/install.cpp") }
            .first { it.isFile }
            .readText()
        assertTrue(source.contains("error = \"${InstallError.CANCELLED}\""))
    }
}
