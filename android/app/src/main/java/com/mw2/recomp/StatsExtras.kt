package com.mw2.recomp

import android.system.Os
import android.system.OsConstants
import java.io.File
import java.util.Locale
import java.util.concurrent.Executor

/**
 * The battery's temperature and the app's memory on the performance counter's
 * line (Settings, "Battery temperature and memory in the counter"; off unless
 * the player turns it on). Each is read on [worker], the temperature once a
 * second at most and the memory once in two; the counter's tick shows what was
 * last read and waits for nothing. A figure the phone does not give is left
 * out of the line.
 */
class StatsExtras(
    private val batteryCelsius: () -> Float,
    private val memoryMb: () -> Int,
    private val worker: Executor,
) {
    @Volatile private var celsius = 0f
    @Volatile private var megabytes = 0
    private var batteryAt: Long? = null
    private var memoryAt: Long? = null

    /** The end of the counter's line at [now] (milliseconds of a clock that only goes forward), starting the reads that are due. */
    fun text(now: Long): String {
        if (due(batteryAt, now, BATTERY_EVERY_MS)) {
            batteryAt = now
            worker.execute { celsius = try { batteryCelsius() } catch (_: Exception) { 0f } }
        }
        if (due(memoryAt, now, MEMORY_EVERY_MS)) {
            memoryAt = now
            worker.execute { megabytes = try { memoryMb() } catch (_: Exception) { 0 } }
        }
        return format(celsius, megabytes)
    }

    private fun due(last: Long?, now: Long, every: Long) = last == null || now - last >= every

    companion object {
        const val BATTERY_EVERY_MS = 1_000L
        const val MEMORY_EVERY_MS = 2_000L

        fun format(celsius: Float, megabytes: Int): String = buildString {
            if (celsius > 0f) append(String.format(Locale.US, " · BAT %.1f°C", celsius))
            if (megabytes > 0) append(" · RAM ").append(megabytes).append(" MB")
        }

        /**
         * What of the run's process is in memory: the game's own memory with
         * the runtime's, which the Java and native heaps do not count. One
         * short line of /proc, where Debug.getPss walks every page of the
         * process. Graphics memory the driver keeps outside it is not in it.
         */
        fun residentMb(): Int =
            residentMb(File("/proc/self/statm").readText(), Os.sysconf(OsConstants._SC_PAGESIZE))

        /** The second figure of /proc/self/statm, in pages, as megabytes; 0 for a line that is not one. */
        fun residentMb(statm: String, pageBytes: Long): Int {
            val pages = statm.trim().split(' ').getOrNull(1)?.toLongOrNull() ?: return 0
            return (pages * pageBytes / (1024 * 1024)).toInt()
        }
    }
}
