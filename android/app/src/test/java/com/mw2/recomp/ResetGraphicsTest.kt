package com.mw2.recomp

import android.content.Context
import org.junit.Assert.assertEquals
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/**
 * The Advanced page's "Reset to automatic" (Prefs.resetGraphics), which says
 * it "puts everything on this page back as a newly installed app has it, and
 * the preset to Automatic": every row of the page is changed, the reset is
 * called, and each row is then what an empty preference file gives. The
 * rows are the page's (activity_settings.xml, page_graphics_advanced), read
 * through Prefs as SettingsActivity.showGraphics reads them.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class ResetGraphicsTest {
    private val context: Context get() = RuntimeEnvironment.getApplication()

    @Before
    fun anEmptyFile() {
        context.getSharedPreferences("mw2", Context.MODE_PRIVATE).edit().clear().commit()
    }

    /** The Advanced page's rows by their names on the page, and the preset. */
    private fun page(prefs: Prefs): Map<String, Any> = linkedMapOf(
        "Preset" to prefs.graphicsPreset,
        "Resolution scale" to Math.round(prefs.resolutionScale * 100f),
        "Frame-rate limit" to if (prefs.fpsFollowsDevice) "Auto" else prefs.fpsLimit,
        "Sun shadows" to prefs.sunShadows,
        "Small graphics chip mode" to prefs.smallGpu,
        "Depth of field" to prefs.depthOfField,
        "Render multiplier" to prefs.renderScale,
        "Dynamic resolution" to prefs.scene,
        "Graphics driver" to listOf(prefs.driverChoiceMade, prefs.driverDirectory, prefs.driverLibrary),
    )

    private fun differing(one: Map<String, Any>, other: Map<String, Any>): List<String> =
        one.keys.filter { one[it] != other[it] }

    @Test
    fun everyRowOfThePageIsAFreshInstallsAgain() {
        // A fresh install: an empty file, and the driver the launcher gives it.
        val first = Prefs(context)
        DriverStore(context).installBundledDefault(first)
        val fresh = page(first)

        val prefs = Prefs(context)
        prefs.resolutionScale = 1.0f
        prefs.fpsLimit = 30
        prefs.sunShadows = GraphicsPresets.SHADOWS_OFF
        prefs.smallGpu = 1
        prefs.depthOfField = false
        prefs.renderScale = 2
        prefs.scene = GraphicsPresets.SCENE_WHOLE
        prefs.driverChoiceMade = true
        prefs.driverDirectory = "/data/user/0/app/files/drivers/own"
        prefs.driverLibrary = "libvulkan_own.so"
        prefs.flush()
        // The depth of field has a row only in a title with a switch for it, and is on in every other.
        val rows = fresh.keys.filter { it != "Depth of field" || Title.hasDepthOfFieldSwitch }
        assertEquals("the rows changed before the reset", rows, differing(fresh, page(Prefs(context))))

        Prefs(context).resetGraphics()
        assertEquals(
            "the rows Reset to automatic left as the player had set them",
            emptyList<String>(), differing(fresh, page(Prefs(context))),
        )
    }
}
