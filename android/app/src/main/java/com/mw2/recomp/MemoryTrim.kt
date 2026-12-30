package com.mw2.recomp

import android.content.ComponentCallbacks2

/** Which of Android's `onTrimMemory` levels the runtime is told of (GameActivity). */
object MemoryTrim {
    /**
     * From RUNNING_LOW up. UI_HIDDEN (20) says the window went away, not that memory is short, and arrives on
     * every switch away: it is passed on so the runtime saves its caches and says so in the log, and cuts nothing
     * (runtime/memory_policy.h, OfTrim). RUNNING_MODERATE asks for nothing.
     */
    fun tellsRuntime(level: Int, runtimeLoaded: Boolean): Boolean =
        runtimeLoaded && level >= ComponentCallbacks2.TRIM_MEMORY_RUNNING_LOW
}
