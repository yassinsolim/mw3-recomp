package com.mw2.recomp

import java.io.File
import java.util.Properties

/**
 * Where the game lives: the game folder and the disc images it is played
 * from (Prefs.gameDirectory, Prefs.discImage, ...), in a file of their own.
 *
 * They used to be keys of the shared preferences, which the launcher's
 * process and the game's (":game") both write. A process writes its whole
 * copy of that file, and a copy read while the other process was writing it,
 * or held from before its write, puts back what it had: on the owner's AYN
 * Thor, a game lost its disc image between two runs and started from a
 * game folder of executables alone ("Could not find zone
 * 'D:\code_post_gfx.ff'", then the title restarting itself without end).
 *
 * Here every change is made to what the file holds then, under a lock, and
 * lands whole (SharedFile): a change to one entry keeps every other entry as
 * the file has it, not as some process remembered it. The rest of the
 * settings are kept the same way since (SettingsFile).
 */
class InstallPlace(private val file: File) {

    private val shared = SharedFile(file)

    /**
     * The entry [key], or "" when it has none. Reads the file each time:
     * another process may have changed it. Under the lock too, so a file
     * being renamed over it is never the one open (Windows, where the tests
     * run, refuses to replace an open file).
     */
    operator fun get(key: String): String = locked { read() }.getProperty(key, "")

    /** Sets [key] to [value] ("" removes it), keeping every other entry as the file has it now. */
    operator fun set(key: String, value: String) = put(mapOf(key to value))

    /** Sets every entry of [entries] at once, as [set] sets one. */
    fun put(entries: Map<String, String>) = change { all ->
        entries.forEach { (key, value) -> if (value.isEmpty()) all.remove(key) else all.setProperty(key, value) }
    }

    /** Whether the file has been written: before that, the entries are still where an older version kept them. */
    fun exists(): Boolean = file.isFile

    /**
     * Writes [entries] (the empty ones left out) when the file does not exist
     * yet, and returns whether it did that: the one-time move of the entries
     * out of the shared preferences. Under the lock, so two processes moving
     * them at once write it once.
     */
    fun createWith(entries: Map<String, String>): Boolean = locked {
        if (file.isFile) return@locked false
        write(Properties().apply { entries.forEach { (key, value) -> if (value.isNotEmpty()) setProperty(key, value) } })
        true
    }

    private fun read(): Properties = Properties().apply {
        try {
            file.inputStream().use { load(it.reader(Charsets.UTF_8)) }
        } catch (_: java.io.FileNotFoundException) {
            // Not written yet: no entries.
        }
    }

    private fun change(edit: (Properties) -> Unit) = locked {
        val entries = read()
        edit(entries)
        write(entries)
    }

    private fun write(entries: Properties) = shared.replace { out ->
        out.writer(Charsets.UTF_8).let { writer ->
            entries.store(writer, null)
            writer.flush()
        }
    }

    private fun <T> locked(work: () -> T): T = shared.locked(work)

    companion object {
        const val GAME_DIRECTORY = "gameDirectory"
        const val DISC_IMAGE = "discImage"
        const val INSTALL_DISC_IMAGE = "installDiscImage"
        const val CHOSEN_IMAGE = "chosenImage"

        /** The last disc image the game was played from, kept when [DISC_IMAGE] is emptied: where to look for it again. */
        const val LAST_DISC_IMAGE = "lastDiscImage"

        /** The entries moved out of the shared preferences, by the names they had there. */
        val KEYS = listOf(GAME_DIRECTORY, DISC_IMAGE, INSTALL_DISC_IMAGE, CHOSEN_IMAGE)
    }
}
