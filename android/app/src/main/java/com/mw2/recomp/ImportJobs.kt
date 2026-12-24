package com.mw2.recomp

import java.io.InputStream
import java.util.concurrent.CopyOnWriteArrayList

/**
 * The cloud documents being copied in at once (InstallActivity.copyIn).
 * Advanced Warfare's picker takes both discs in one go, and each document
 * that is only a stream gets its own copy: each [Job] has its own
 * go-ahead, so one copy that ends does not stop another, and the screen
 * stays busy while any copy runs.
 */
class ImportJobs {
    class Job {
        @Volatile
        var going = true
            private set

        /** The stream the copy reads, closed by [cancelAll] so a read that waits on the network ends. */
        @Volatile
        var stream: InputStream? = null

        internal fun cancel() {
            going = false
            try { stream?.close() } catch (_: Throwable) {}
        }
    }

    private val jobs = CopyOnWriteArrayList<Job>()

    /** Whether any copy is running. */
    val busy: Boolean get() = jobs.isNotEmpty()

    fun start(): Job = Job().also { jobs += it }

    fun finish(job: Job) {
        jobs -= job
    }

    /** Stops every copy: the player cancelled, or the screen is closing. */
    fun cancelAll() {
        for (job in jobs) job.cancel()
    }
}
