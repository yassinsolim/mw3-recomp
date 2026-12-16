package com.mw2.recomp

import java.io.File

/**
 * The phone's thermal zones (`/sys/class/thermal/thermal_zone<N>/type` and `.../temp`), read for the
 * performance card's two heat figures: the chip's ([chip]) and the graphics chip's ([gpu]).
 *
 * The folder is listed and every zone's `type` read once, on the first [read]; after that a read opens
 * the GPU zones' `temp` files and the one zone that gave the chip figure (found by its name and kept),
 * not up to twenty zones as a scan every half second did. The chip zone is looked for again only when it
 * stops giving a plausible figure.
 *
 * Every call reads files: not for the UI thread. The class keeps state and is not thread-safe; one
 * thread (GameActivity's `thermal` executor) owns it.
 */
class ThermalZones(private val source: Source) {
    /** Where the zones come from: the file system on the phone, a fake in a test. */
    interface Source {
        /** Names of the zone folders (`thermal_zone0`...), null where the folder cannot be listed. */
        fun zoneNames(): List<String>?

        /** The text of [file] (`type` or `temp`) in [zone], null where it cannot be read. */
        fun read(zone: String, file: String): String?
    }

    /** Degrees Celsius; null where there is no readable zone of that kind: never a made-up figure. */
    class Reading(val chip: Float?, val gpu: Float?)

    private class Zone(val name: String, val index: Int, val type: String)

    private var zones: List<Zone>? = null
    private var chipZone: Zone? = null
    private val failures = HashMap<String, Int>()  // zone name to its failed `temp` reads in a row

    fun read(): Reading {
        val all = zones ?: scan().also { zones = it }
        val gpu = GpuHeat.hottestGpu(
            all.filter { GpuHeat.isGpuZone(it.type) }
                .map { GpuHeat.Zone(it.type, readTemp(it) ?: "") },
        )
        return Reading(chip(all), gpu)
    }

    private fun scan(): List<Zone> =
        (source.zoneNames() ?: emptyList())
            .filter { it.startsWith(ZONE_PREFIX) }
            .map { name ->
                val index = name.removePrefix(ZONE_PREFIX).toIntOrNull() ?: -1
                Zone(name, index, source.read(name, "type")?.trim()?.lowercase() ?: "")
            }
            // thermal_zone2 before thermal_zone10, as the numbers run; listFiles gives no order.
            .sortedWith(compareBy({ if (it.index < 0) Int.MAX_VALUE else it.index }, { it.name }))

    /**
     * The first of zones 0 to 19 that reads 20 to 105 degrees and is named for the chip ([isChipZone]), else
     * the first that reads in that range at all. Only a zone found by its name is kept for the next read: the
     * other kind could give way to a named one that is still too cold to read plausibly.
     */
    private fun chip(all: List<Zone>): Float? {
        chipZone?.let { zone ->
            chipCelsius(zone)?.let { return it }
            chipZone = null
        }
        var fallback: Float? = null
        for (zone in all) {
            if (zone.index !in 0..19) continue
            val c = chipCelsius(zone) ?: continue
            if (isChipZone(zone.type)) {
                chipZone = zone
                return c
            }
            if (fallback == null) fallback = c
        }
        return fallback
    }

    private fun chipCelsius(zone: Zone): Float? {
        val raw = readTemp(zone)?.trim()?.toLongOrNull() ?: return null
        val c = if (raw > 1000) raw / 1000f else raw.toFloat()
        return if (c in 20.0f..105.0f) c else null
    }

    /**
     * A zone's `temp` text, null where it cannot be read. A zone whose read failed [GIVE_UP_AFTER] times in a
     * row is not opened again: where the phone's SELinux policy refuses the file, every open is a denial in
     * the log, and the card would write up to twenty of them every half second.
     */
    private fun readTemp(zone: Zone): String? {
        val failed = failures[zone.name] ?: 0
        if (failed >= GIVE_UP_AFTER) return null
        val text = source.read(zone.name, "temp")
        if (text == null) failures[zone.name] = failed + 1 else if (failed != 0) failures.remove(zone.name)
        return text
    }

    companion object {
        private const val ZONE_PREFIX = "thermal_zone"
        private const val GIVE_UP_AFTER = 3

        /** Kernel zone names for the processor: cpu, soc, ap, Qualcomm tsens, MediaTek mtktscpu. [type] is lower case. */
        fun isChipZone(type: String): Boolean =
            type.contains("cpu") || type.contains("soc") || type.contains("ap") ||
                type.contains("tsens") || type.contains("mtktscpu")

        /** The phone's own `/sys/class/thermal`. */
        fun sysfs(): Source = object : Source {
            override fun zoneNames(): List<String>? = File("/sys/class/thermal").list()?.toList()

            override fun read(zone: String, file: String): String? =
                try { File("/sys/class/thermal/$zone/$file").readText() } catch (_: Exception) { null }
        }
    }
}
