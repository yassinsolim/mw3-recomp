package com.mw2.recomp

import java.io.File

/**
 * The player's `.env` in the title's home, read as the runtime reads it
 * (runtime/settings.cpp): `files/.env` for the campaign and `files/mp/.env`
 * for the multiplayer (`Title.home`; docs/android.md, "Three places"). Not
 * `files/game/.env`: that one takes only the graphics driver's variables and
 * the diagnostic switches. A line is `MW2_NAME=value` with trailing spaces and
 * carriage returns dropped; the first line of a name is the one that counts,
 * and an empty value is none. A byte order mark before the first line (a
 * file saved as "UTF-8 with BOM") is not part of it.
 *
 * The app needs it for the one setting it decides for itself before the
 * runtime starts: whether the picture is drawn for a small graphics chip
 * (`MW2_SMALL_GPU`). A `.env` that says so is the player's word over what
 * the app would find out of the chip, where the setting is left on Auto.
 */
object EnvFile {
    /** The value of [name] in [lines], or null where there is no line for it or its value is empty. */
    fun value(lines: List<String>, name: String): String? {
        for ((i, raw) in lines.withIndex()) {
            val line = (if (i == 0) raw.removePrefix("\uFEFF") else raw).trimEnd('\r', ' ')
            if (!line.startsWith("MW2_")) continue
            val at = line.indexOf('=')
            if (at < 0 || line.substring(0, at) != name) continue
            return line.substring(at + 1).ifEmpty { null }
        }
        return null
    }

    /** [value] of the file, or null where it cannot be read. */
    fun value(file: File, name: String): String? =
        try {
            if (file.isFile) value(file.readLines(), name) else null
        } catch (_: java.io.IOException) {
            null
        }

    /**
     * Whether the run is for a small chip: the Small graphics chip mode when
     * it is not Auto ([smallGpu] 1 or 2), else the `.env`'s `MW2_SMALL_GPU`
     * (the runtime reads any value but "0" as on), else what the chip is
     * ([detected]).
     */
    fun smallChip(smallGpu: Int, envValue: String?, detected: () -> Boolean): Boolean = when (smallGpu) {
        1 -> true
        2 -> false
        else -> if (envValue != null) envValue != "0" else detected()
    }
}
