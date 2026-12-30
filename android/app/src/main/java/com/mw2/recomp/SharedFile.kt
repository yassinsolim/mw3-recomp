package com.mw2.recomp

import java.io.File
import java.io.OutputStream
import java.io.RandomAccessFile
import java.nio.file.Files
import java.nio.file.StandardCopyOption

/**
 * A small file the launcher's process and the game's (":game") both change.
 * Every change is made under a lock on the file that any process takes, and
 * lands by renaming a whole new file over the old: a reader sees the old file
 * or the new one, never half of one and never none.
 */
class SharedFile(val file: File) {

    private val lockFile = File(file.path + ".lock")

    /** Writes a new file beside the old and renames it over it whole. Only inside [locked]. */
    fun replace(write: (OutputStream) -> Unit) {
        file.parentFile?.mkdirs()
        val fresh = File(file.path + ".new")
        fresh.outputStream().use { out ->
            write(out)
            out.flush()
            out.fd.sync()
        }
        try {
            Files.move(fresh.toPath(), file.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING)
        } catch (_: java.nio.file.AtomicMoveNotSupportedException) {
            Files.move(fresh.toPath(), file.toPath(), StandardCopyOption.REPLACE_EXISTING)
        }
    }

    /**
     * [work] while holding the lock every process takes to change the file.
     * A process holds a file's lock once: its own threads take turns first.
     */
    fun <T> locked(work: () -> T): T = synchronized(THREADS) {
        lockFile.parentFile?.mkdirs()
        RandomAccessFile(lockFile, "rw").use { lock ->
            lock.channel.lock().use { work() }
        }
    }

    private companion object {
        val THREADS = Any()
    }
}
