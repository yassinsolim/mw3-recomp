package com.mw2.recomp

import android.app.DownloadManager
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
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
}
