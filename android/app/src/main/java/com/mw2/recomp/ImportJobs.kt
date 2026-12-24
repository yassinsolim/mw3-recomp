package com.mw2.recomp

import java.io.File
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
    class Job(
        /** The document's size, 0 when the provider did not say. */
        val size: Long = 0,
    ) {
        /** The bytes written so far. */
        @Volatile
        var copied = 0L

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

    fun start(size: Long = 0): Job = Job(size).also { jobs += it }

    /**
     * The space a new copy to [destination] has, with [free] bytes free on
     * the drive: what the copies already running still have to write is not
     * its to take. Without this both discs chosen together were each
     * measured against the whole free space, both started, and the drive
     * filled part-way through gigabytes of copying.
     */
    fun room(free: Long, destination: File): Long = ImportCopy.room(free, destination) - owed()

    /** The bytes the running copies of known size have still to write. */
    private fun owed(): Long = jobs.sumOf { if (it.size > 0) maxOf(0L, it.size - it.copied) else 0L }

    fun finish(job: Job) {
        jobs -= job
    }

    /** Stops every copy: the player cancelled, or the screen is closing. */
    fun cancelAll() {
        for (job in jobs) job.cancel()
    }
}
