package com.mw2.recomp

/**
 * What an app can honestly say about the graphics chip's heat on stock Android, no root.
 *
 * - A GPU temperature exists only where the phone lets an app read a thermal zone named for the
 *   graphics chip: `/sys/class/thermal/thermal_zone<N>/type` and `.../temp`. Android's own policy gives
 *   the `sysfs_thermal` files to no app (AOSP system/sepolicy has no app-domain rule for them), so it
 *   is the maker's policy that decides, phone by phone: [GameActivity] reads and shows a number only
 *   where the read worked and the zone is a GPU's ([hottestGpu]), and says so where it did not.
 * - `HardwarePropertiesManager.getDeviceTemperatures` is no way round it: its service refuses
 *   every caller that is not a device or profile owner, the VR listener or a holder of the signature
 *   permission DEVICE_POWER (HardwarePropertiesManagerService.enforceHardwarePropertiesRetrievalAllowed).
 * - `PowerManager.getCurrentThermalStatus` (Android 10 and later) is open to every app, but is the
 *   whole phone's state in seven words, not a chip's: shown as "heat state of the whole phone"
 *   ([statusLevel]), never as a GPU figure. `getThermalHeadroom` is the same kind of number
 *   (distance to throttling, no degrees) and is not shown.
 *
 * Nothing here estimates a temperature: a figure comes from a zone read, or there is none.
 */
object GpuHeat {
    /** A thermal zone as the file system gives it: its `type` and the text of its `temp`. */
    data class Zone(val type: String, val temp: String)

    /** Kernel zone names for graphics chips: Qualcomm gpuss-N and gpu-usr, MediaTek mtktsgpu, Exynos GPU, kgsl, mali. */
    fun isGpuZone(type: String): Boolean {
        val name = type.trim().lowercase()
        if (name.isEmpty()) return false
        if (name.contains("gpu")) return true
        return name.split(Regex("[^a-z0-9]+")).any { it.startsWith("kgsl") || it == "mali" }
    }

    /**
     * A zone's text in degrees Celsius: kernels write millidegrees (54000) and a few whole degrees (54).
     * Null for text that is no number, and for a value outside 10 to 120 degrees: a sensor that is
     * not connected reads 0 or -274000 or a counter, and is not a temperature.
     */
    fun celsius(text: String): Float? {
        val raw = text.trim().toLongOrNull() ?: return null
        val degrees = if (raw > 1000L || raw < -1000L) raw / 1000f else raw.toFloat()
        return if (degrees in 10f..120f) degrees else null
    }

    /** The hottest of the GPU zones that gave a degree, or null where there is none: never a made-up number. */
    fun hottestGpu(zones: List<Zone>): Float? =
        zones.filter { isGpuZone(it.type) }.mapNotNull { celsius(it.temp) }.maxOrNull()

    /** 0 normal, 1 light, 2 moderate, 3 severe, 4 critical or worse; null for a status Android did not give (below 0). */
    fun statusLevel(status: Int): Int? = if (status < 0) null else status.coerceAtMost(4)
}
