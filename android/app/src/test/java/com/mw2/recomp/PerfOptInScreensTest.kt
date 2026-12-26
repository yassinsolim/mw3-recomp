package com.mw2.recomp

import android.content.Context
import com.mw2.recomp.PerfOptIn.Verdict
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/**
 * The server check behind the performance reports' switch outlives the
 * Settings screen that started it (up to 30 seconds): the screen can be
 * rotated, or left and opened again, meanwhile. A player who turned the
 * switch on, then off on the new screen, had reports switched on behind the
 * off switch by the old screen's late answer, as each screen kept its own
 * count of which check stands (PerfOptIn).
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class PerfOptInScreensTest {
    private val context: Context get() = RuntimeEnvironment.getApplication()

    @Before
    fun anEmptyFile() {
        context.getSharedPreferences("mw2", Context.MODE_PRIVATE).edit().clear().commit()
        // The settings screen asks for the phone's graphics chip (DeviceInfo.gpu), which Robolectric's package manager cannot say; it is kept.
        File(context.filesDir, "gpu.txt").writeText(android.os.Build.FINGERPRINT + "\nTest GPU\n")
    }

    private fun optInOf(screen: SettingsActivity): PerfOptIn =
        SettingsActivity::class.java.getDeclaredField("perfOptIn").apply { isAccessible = true }.get(screen) as PerfOptIn

    @Test
    fun aSwitchTurnedOffOnAnotherSettingsScreenStopsTheLateAnswer() {
        val first = Robolectric.buildActivity(SettingsActivity::class.java).create().start().resume()
        val check = optInOf(first.get()).begin()
        first.pause().stop().destroy()
        val second = Robolectric.buildActivity(SettingsActivity::class.java).create().start().resume().get()
        optInOf(second).cancel()
        assertEquals("the old screen's late answer switched reports on behind the off switch",
            Verdict.IGNORE, optInOf(first.get()).settle(check, answers = true))
    }
}
