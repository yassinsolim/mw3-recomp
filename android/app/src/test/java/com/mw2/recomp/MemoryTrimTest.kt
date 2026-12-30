package com.mw2.recomp

import android.content.ComponentCallbacks2
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Test

class MemoryTrimTest {
    @Test
    fun theRuntimeHearsOfEveryLevelThatMeansPressure() {
        val told = listOf(
            ComponentCallbacks2.TRIM_MEMORY_RUNNING_MODERATE,
            ComponentCallbacks2.TRIM_MEMORY_RUNNING_LOW,
            ComponentCallbacks2.TRIM_MEMORY_RUNNING_CRITICAL,
            ComponentCallbacks2.TRIM_MEMORY_UI_HIDDEN,
            ComponentCallbacks2.TRIM_MEMORY_BACKGROUND,
            ComponentCallbacks2.TRIM_MEMORY_MODERATE,
            ComponentCallbacks2.TRIM_MEMORY_COMPLETE,
        ).filter { MemoryTrim.tellsRuntime(it, runtimeLoaded = true) }
        assertEquals(listOf(10, 15, 20, 40, 60, 80), told)
    }

    /** The call would be an UnsatisfiedLinkError: Android can warn before the game's library is loaded. */
    @Test
    fun nothingIsToldBeforeTheLibraryIsLoaded() {
        assertFalse(MemoryTrim.tellsRuntime(ComponentCallbacks2.TRIM_MEMORY_COMPLETE, runtimeLoaded = false))
    }
}
