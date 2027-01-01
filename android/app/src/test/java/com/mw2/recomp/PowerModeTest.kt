package com.mw2.recomp

import android.content.Context
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class PowerModeTest {
    private val k56 = listOf(60f)
    private val thor = listOf(60f, 120f)

    @Before
    fun anEmptyFile() {
        context.getSharedPreferences("mw2", Context.MODE_PRIVATE).edit().clear().commit()
    }

    private val context: Context get() = RuntimeEnvironment.getApplication()

    @Test
    fun aFreshInstallIsBalanced() {
        assertEquals(PowerMode.BALANCED, Prefs(context).powerMode)
    }

    @Test
    fun autoStartsAtSixtyUnlessPerformanceIsChosen() {
        val steps = FrameRates.steps(thor)
        assertEquals(listOf(60, 30), PowerMode.steps(PowerMode.BALANCED, steps, thor))
        assertEquals(steps, PowerMode.steps(PowerMode.PERFORMANCE, steps, thor))
        assertEquals(120, steps.first())
    }

    @Test
    fun theSaversLimitIsOneTheScreenShowsEvenly() {
        assertEquals(40, PowerMode.saverLimit(thor))
        assertEquals(40, PowerMode.saverLimit(listOf(60f, 118.4f)))
        assertEquals(45, PowerMode.saverLimit(listOf(60f, 90f)))
        assertEquals(30, PowerMode.saverLimit(k56))
    }

    @Test
    fun theSaverFallsToThirtyWhereTheScreenIsHeldAtSixty() {
        assertTrue(PowerMode.uneven(PowerMode.SAVER, 40, 60f))
        assertEquals(false, PowerMode.uneven(PowerMode.SAVER, 40, 119.9f))
        assertEquals(false, PowerMode.uneven(PowerMode.SAVER, 45, 90f))
        assertEquals(false, PowerMode.uneven(PowerMode.SAVER, 30, 60f))
        // A player's own limit is the player's in the other modes.
        assertEquals(false, PowerMode.uneven(PowerMode.BALANCED, 40, 60f))
    }

    @Test
    fun aRunThatFollowsTheDeviceAlwaysHasARate() {
        for (modes in listOf(k56, thor, listOf(60f, 90f), listOf(50f), emptyList()))
            for (mode in listOf(PowerMode.BALANCED, PowerMode.SAVER, PowerMode.PERFORMANCE)) {
                val steps = PowerMode.steps(mode, FrameRates.steps(modes), modes)
                assertTrue("$modes in $mode", steps.isNotEmpty())
                assertEquals("$modes in $mode", steps.sortedDescending().distinct(), steps)
            }
    }

    @Test
    fun onlyTheSaverTouchesALimitThePlayerChose() {
        assertEquals(120, PowerMode.limit(PowerMode.BALANCED, 120, thor))
        assertEquals(120, PowerMode.limit(PowerMode.PERFORMANCE, 120, thor))
        assertEquals(40, PowerMode.limit(PowerMode.SAVER, 120, thor))
        // A slower one than the saver's own is the player's.
        assertEquals(30, PowerMode.limit(PowerMode.SAVER, 30, thor))
        // The limits between 30 and 60: the player's in every mode, but the saver has 30 where the screen shows neither evenly.
        for (chosen in listOf(40, 45)) for (mode in listOf(PowerMode.BALANCED, PowerMode.PERFORMANCE)) {
            assertEquals(chosen, PowerMode.limit(mode, chosen, k56))
            assertFalse(PowerMode.uneven(mode, chosen, 60f))
        }
        assertEquals(40, PowerMode.limit(PowerMode.SAVER, 45, thor))
        assertEquals(30, PowerMode.limit(PowerMode.SAVER, 45, k56))
    }

    @Test
    fun theSaverMakesNoSceneLarger() {
        fun saver(scene: Int, resolution: Int, mali: Boolean) =
            PowerMode.sceneOptions(PowerMode.SAVER, ResolutionScale.sceneOptions(scene, resolution, mali)).toMap()

        assertEquals(mapOf("MW2_SCENE_CEILING" to "75"), saver(GraphicsPresets.SCENE_FOLLOWS, 100, false))
        assertEquals(mapOf("MW2_SCENE_CEILING" to "50"), saver(GraphicsPresets.SCENE_FOLLOWS, 50, true))
        assertEquals(mapOf("MW2_SCENE_SHARE" to "70"), saver(GraphicsPresets.SCENE_SMALLER, 100, false))
        assertEquals(
            mapOf("MW2_SCENE" to "console", "MW2_SCENE_SHARE" to "75"), saver(GraphicsPresets.SCENE_WHOLE, 100, false),
        )
    }

    @Test
    fun onlyTheSaverStepsDownWithTheHeatAndNotBackAtOnce() {
        val balanced = HeatStep(PowerMode.BALANCED)
        assertEquals(false, balanced.changed(6, 0))
        val saver = HeatStep(PowerMode.SAVER)
        assertEquals(false, saver.changed(1, 0))
        assertEquals(true, saver.changed(2, 1_000))
        assertTrue(saver.on)
        // Cooler half a minute later, which is the step's own doing.
        assertEquals(false, saver.changed(1, 31_000))
        assertEquals(true, saver.changed(1, 121_000))
        assertEquals(false, saver.on)
    }

    @Test
    fun theOtherModesLeaveTheSceneAlone() {
        val options = ResolutionScale.sceneOptions(GraphicsPresets.SCENE_WHOLE, 100, false)
        assertEquals(options, PowerMode.sceneOptions(PowerMode.BALANCED, options))
        assertEquals(options, PowerMode.sceneOptions(PowerMode.PERFORMANCE, options))
    }

    @Test
    fun thePlayersOwnSettingsOutliveTheSaver() {
        val prefs = Prefs(context)
        prefs.fpsLimit = 60
        val preset = prefs.graphicsPreset
        prefs.powerMode = PowerMode.SAVER
        assertTrue(prefs.runLimit <= 45)
        assertEquals(60, prefs.fpsLimit)
        assertEquals(preset, prefs.graphicsPreset)
        prefs.powerMode = PowerMode.BALANCED
        assertEquals(60, prefs.runLimit)
    }

    @Test
    fun quiet60HoldsSixtyFpsWithSmallerSceneAndThirtyFpsMenus() {
        val steps = FrameRates.steps(thor)
        assertEquals(listOf(60, 30), PowerMode.steps(PowerMode.QUIET_60, steps, thor))
        assertEquals(60, PowerMode.limit(PowerMode.QUIET_60, 120, thor))
        assertEquals(45, PowerMode.limit(PowerMode.QUIET_60, 45, thor))
        assertEquals(PowerMode.MENU_LIMIT, PowerMode.menuLimit(PowerMode.QUIET_60))
        assertEquals("quiet 60", PowerMode.name(PowerMode.QUIET_60))
        assertEquals(false, HeatStep(PowerMode.QUIET_60).changed(6, 0))
        assertEquals(
            mapOf("MW2_SCENE_CEILING" to "75"),
            PowerMode.sceneOptions(PowerMode.QUIET_60, ResolutionScale.sceneOptions(GraphicsPresets.SCENE_FOLLOWS, 100, false)).toMap(),
        )
        val prefs = Prefs(context)
        prefs.fpsLimit = 120
        prefs.powerMode = PowerMode.QUIET_60
        assertEquals(PowerMode.QUIET_60, prefs.powerMode)
        assertEquals(60, prefs.runLimit)
        assertEquals(120, prefs.fpsLimit)
    }

    @Test
    fun autosLimitIsTheFirstOfItsSteps() {
        // The runtime starts its governor at the first step and its limiter at the limit.
        val prefs = Prefs(context)
        for (mode in listOf(PowerMode.BALANCED, PowerMode.QUIET_60, PowerMode.SAVER, PowerMode.PERFORMANCE)) {
            prefs.powerMode = mode
            assertEquals(prefs.fpsSteps.first(), prefs.runLimit)
        }
    }

    @Test
    fun theMenusAreUntouchedByTheModeButThePerformance() {
        // MW2_MENU_FPS is the runtime's own rate for every mode's menus but
        // the performance's, where nothing is bounded.
        assertEquals(PowerMode.MENU_LIMIT, PowerMode.menuLimit(PowerMode.BALANCED))
        assertEquals(PowerMode.MENU_LIMIT, PowerMode.menuLimit(PowerMode.SAVER))
        assertEquals(0, PowerMode.menuLimit(PowerMode.PERFORMANCE))
    }

    @Test
    fun theModeIsNamedForTheLog() {
        assertEquals("balanced", PowerMode.name(PowerMode.BALANCED))
        assertEquals("battery saver", PowerMode.name(PowerMode.SAVER))
        assertEquals("performance", PowerMode.name(PowerMode.PERFORMANCE))
        // Another mode is the balanced one's, as Prefs holds a number by it.
        assertEquals("balanced", PowerMode.name(9))
    }
}
