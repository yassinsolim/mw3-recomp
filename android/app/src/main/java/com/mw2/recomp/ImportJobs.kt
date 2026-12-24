package com.mw2.recomp

import java.io.InputStream

/**
 * The cloud documents being copied in (InstallActivity.copyIn), as the
 * activity kept them: one flag for every copy and one stream.
 */
class ImportJobs {
    @Volatile
    private var copying = false

    @Volatile
    private var active: InputStream? = null

    inner class Job {
        val going: Boolean get() = copying

        var stream: InputStream?
            get() = active
            set(value) { active = value }
    }

    val busy: Boolean get() = copying

    fun start(): Job {
        copying = true
        return Job()
    }

    fun finish(job: Job) {
        copying = false
    }

    fun cancelAll() {
        copying = false
        try { active?.close() } catch (_: Throwable) {}
    }
}
