package com.mw2.recomp

import android.content.Context
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/**
 * "Double-tap the look area to sprint" beside "Tap the look area to fire",
 * in the preference file: whichever of the two is turned on first, the
 * double tap is not used while a tap there fires, and the player's choice
 * for it is kept for when that is off again.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class LookSprintSettingsTest {
    private val context: Context get() = RuntimeEnvironment.getApplication()

    @Before
    fun anEmptyFile() {
        context.getSharedPreferences("mw2", Context.MODE_PRIVATE).edit().clear().commit()
    }

    @Test
    fun neitherIsOnInANewInstall() {
        val prefs = Prefs(context)
        assertFalse(prefs.lookSprint)
        assertFalse(prefs.tapToFire)
        assertFalse(prefs.lookSprintActs)
    }

    @Test
    fun theDoubleTapFirstThenTapToFire() {
        val prefs = Prefs(context)
        prefs.lookSprint = true
        assertTrue(prefs.lookSprintActs)
        prefs.tapToFire = true
        assertFalse(prefs.lookSprintActs)
        assertTrue("the player's choice is kept", prefs.lookSprint)
        prefs.tapToFire = false
        assertTrue(prefs.lookSprintActs)
    }

    @Test
    fun tapToFireFirstThenTheDoubleTap() {
        val prefs = Prefs(context)
        prefs.tapToFire = true
        assertFalse(prefs.lookSprintActs)
        prefs.lookSprint = true
        assertFalse(prefs.lookSprintActs)
        assertTrue("the player's choice is kept", prefs.lookSprint)
        assertTrue(prefs.tapToFire)
        prefs.tapToFire = false
        assertTrue(prefs.lookSprintActs)
    }

    @Test
    fun anotherReaderOfTheFileSeesTheSame() {
        // The game is a process of its own with a Prefs of its own.
        Prefs(context).apply { lookSprint = true; tapToFire = true }
        assertFalse(Prefs(context).lookSprintActs)
        Prefs(context).tapToFire = false
        assertTrue(Prefs(context).lookSprintActs)
    }
}
