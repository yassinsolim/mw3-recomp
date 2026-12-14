package com.mw2.recomp

import android.app.DownloadManager
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class UpdateInstallTest {

    @Test
    fun aFinishedDownloadGoesToTheInstaller() {
        assertEquals(UpdateInstall.Outcome.INSTALL, UpdateInstall.outcome(DownloadManager.STATUS_SUCCESSFUL))
    }

    @Test
    fun aDownloadOnItsWayIsWaitedFor() {
        for (status in listOf(DownloadManager.STATUS_PENDING, DownloadManager.STATUS_RUNNING, DownloadManager.STATUS_PAUSED)) {
            assertEquals("status $status", UpdateInstall.Outcome.WAIT, UpdateInstall.outcome(status))
        }
    }

    @Test
    fun aFailedDownloadIsSaidAndNotInstalled() {
        assertEquals(UpdateInstall.Outcome.FAILED, UpdateInstall.outcome(DownloadManager.STATUS_FAILED))
    }

    @Test
    fun aDownloadTheManagerDoesNotKnowIsLetGo() {
        // Removed by the player from the system's list of downloads, or by the system: nothing to install, nothing to say.
        assertEquals(UpdateInstall.Outcome.GONE, UpdateInstall.outcome(null))
        assertEquals(UpdateInstall.Outcome.GONE, UpdateInstall.outcome(-1))
    }

    @Test
    fun everyStatusTheManagerHasIsDecided() {
        val statuses = listOf(
            DownloadManager.STATUS_PENDING, DownloadManager.STATUS_RUNNING, DownloadManager.STATUS_PAUSED,
            DownloadManager.STATUS_SUCCESSFUL, DownloadManager.STATUS_FAILED,
        )
        assertEquals(5, statuses.toSet().size)
        for (status in statuses) assertNotEquals("status $status", UpdateInstall.Outcome.GONE, UpdateInstall.outcome(status))
    }

    @Test
    fun theInstallerIsAskedByItsOwnActionNotByViewingTheFile() {
        // ACTION_VIEW on a package archive is answered by file managers and archive viewers as well, and the player is then
        // asked which of them to use: this is the action only the package installer answers.
        assertEquals("android.intent.action.INSTALL_PACKAGE", UpdateInstall.INSTALL_ACTION)
        assertNotEquals("android.intent.action.VIEW", UpdateInstall.INSTALL_ACTION)
        assertEquals("application/vnd.android.package-archive", UpdateInstall.PACKAGE_TYPE)
    }

    private val request = UpdateInstall.Request("https://example.org/releases/download/v1.0.11/app.apk", 10011, 98765L, 7L)

    @Test
    fun aRequestIsKeptAndReadBackWhole() {
        val waiting = UpdateInstall.Request("https://example.org/a|b.apk?x=1&y=2", 10011, 98765L)
        assertEquals(-1L, waiting.downloadId)
        assertEquals(waiting, UpdateInstall.Request.decode(waiting.encode()))
        assertEquals(request, UpdateInstall.Request.decode(request.encode()))
    }

    @Test
    fun aRequestThatIsNotWellFormedIsNone() {
        for (text in listOf(null, "", "x", "1|2|3", "a|2|3|http://u", "1|b|3|http://u", "1|2|c|http://u", "1|2|3|")) {
            assertNull("'$text'", UpdateInstall.Request.decode(text))
        }
    }

    @Test
    fun anUpdateThatIsInstalledAlreadyIsLetGoWhateverTheDownloadDid() {
        // The player updated another way, from the system's "Download complete" notice, say: the version asked for, or a
        // newer one, is the installed app.
        for (installed in listOf(10011, 10012, 20000)) {
            for (status in listOf(DownloadManager.STATUS_SUCCESSFUL, DownloadManager.STATUS_RUNNING, DownloadManager.STATUS_FAILED, null)) {
                assertEquals("$installed, $status", UpdateInstall.Outcome.INSTALLED, UpdateInstall.resume(request, installed, status))
            }
        }
    }

    @Test
    fun anOlderAppInstalledLeavesItToTheDownload() {
        assertEquals(UpdateInstall.Outcome.INSTALL, UpdateInstall.resume(request, 10010, DownloadManager.STATUS_SUCCESSFUL))
        assertEquals(UpdateInstall.Outcome.WAIT, UpdateInstall.resume(request, 10010, DownloadManager.STATUS_RUNNING))
        assertEquals(UpdateInstall.Outcome.FAILED, UpdateInstall.resume(request, 10010, DownloadManager.STATUS_FAILED))
        assertEquals(UpdateInstall.Outcome.GONE, UpdateInstall.resume(request, 10010, null))
    }

    @Test
    fun aReleaseThatSaysNoVersionIsNeverTakenForInstalled() {
        val unknown = request.copy(code = 0)
        assertFalse(UpdateInstall.isInstalled(unknown, 10000))
        assertEquals(UpdateInstall.Outcome.INSTALL, UpdateInstall.resume(unknown, 10000, DownloadManager.STATUS_SUCCESSFUL))
    }

    @Test
    fun aDownloadIsHandedOnOnlyAtTheSizeTheReleaseSays() {
        assertTrue(UpdateInstall.sizeMatches(98765L, 98765L))
        assertFalse(UpdateInstall.sizeMatches(98765L, 98764L))
        assertFalse(UpdateInstall.sizeMatches(98765L, 98766L))
        assertFalse(UpdateInstall.sizeMatches(98765L, 0L))
    }

    @Test
    fun aReleaseThatSaysNoSizeIsNotHeldToOne() {
        assertTrue(UpdateInstall.sizeMatches(0L, 98765L))
        assertTrue(UpdateInstall.sizeMatches(-1L, 98765L))
    }
}
