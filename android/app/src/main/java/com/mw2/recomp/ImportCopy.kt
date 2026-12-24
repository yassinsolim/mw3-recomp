package com.mw2.recomp

import java.io.File
import java.io.IOException
import java.io.InputStream
import java.nio.file.AtomicMoveNotSupportedException
import java.nio.file.Files
import java.nio.file.StandardCopyOption

/**
 * The copy a cloud document is given before the runtime's installer can read
 * it (InstallActivity.importDocument): gigabytes, read from a stream that may
 * take many minutes, during which the system may end the app.
 *
 * The bytes go to [partial], in a folder of its own beside the copy, and take
 * the copy's name only once the whole document is there. A copy the process
 * did not live to finish is then a file in that folder that nothing reads
 * and that the next import removes ([clearPartials]), not a file of the
 * right name, partly written, that stays in the import folder until some
 * later install succeeds and that takes the very space a second try needs.
 * No document the player imported can lie in that folder (a document's name
 * has no '/'), so clearing it never removes one, whatever it is called.
 */
object ImportCopy {
    /** The folder, inside the import folder, where copies lie until they are whole. */
    const val PARTIALS = ".partial"

    /** The copies running in this process, by the path of their partial file. */
    private val running = HashSet<String>()

    /** Where the copy to [destination] is written until it is whole. */
    fun partial(destination: File): File = File(File(destination.parentFile, PARTIALS), destination.name)

    /**
     * Removes from [folder] the partial copies that an earlier process left.
     * Does nothing while a copy of this process runs (another screen, or a
     * screen that was closed and whose copy is still stopping): its partial
     * file is in the same folder.
     */
    fun clearPartials(folder: File) {
        synchronized(running) {
            if (running.isNotEmpty()) return
            File(folder, PARTIALS).listFiles()?.forEach { if (it.isFile) it.delete() }
        }
    }

    /**
     * The space a copy to [destination] has, with [free] bytes free on its
     * drive: its partial file, which a copy the system ended mid-way left,
     * is written over. A file already under its name is not: it stays until
     * the new copy is whole, so both are on the drive at once.
     */
    fun room(free: Long, destination: File): Long {
        val partial = partial(destination)
        return if (partial.isFile) free + partial.length() else free
    }

    sealed class Result {
        object Done : Result()
        object Cancelled : Result()
        class Short(val expected: Long, val copied: Long) : Result()
        class Failed(val error: Throwable) : Result()
    }

    /**
     * Copies [input] to [destination], [size] bytes long when known (0 when
     * not), while [keepGoing] says so; [progress] is told the bytes copied so
     * far. A file already under [destination]'s name is replaced only by a
     * whole copy, in one step, and is left as it was otherwise. Nothing new is
     * left under either name unless the result is [Result.Done]. A second copy
     * to the same name while one runs is refused, and touches nothing.
     */
    fun copy(input: InputStream, destination: File, size: Long, keepGoing: () -> Boolean, progress: (Long) -> Unit = {}): Result {
        val partial = partial(destination)
        synchronized(running) {
            if (!running.add(partial.path)) {
                return Result.Failed(IOException("${destination.name} is already being copied"))
            }
        }
        try {
            return copyTo(input, partial, destination, size, keepGoing, progress)
        } finally {
            synchronized(running) { running.remove(partial.path) }
        }
    }

    private fun copyTo(
        input: InputStream,
        partial: File,
        destination: File,
        size: Long,
        keepGoing: () -> Boolean,
        progress: (Long) -> Unit,
    ): Result {
        var copied = 0L
        try {
            val folder = partial.parentFile!!
            if (!folder.isDirectory && !folder.mkdirs()) throw IOException("could not make ${folder.name}")
            partial.outputStream().use { output ->
                val buffer = ByteArray(1 shl 20)
                while (keepGoing()) {
                    val read = input.read(buffer)
                    if (read <= 0) break
                    output.write(buffer, 0, read)
                    copied += read
                    progress(copied)
                }
            }
        } catch (error: Throwable) {
            partial.delete()
            return if (!keepGoing()) Result.Cancelled else Result.Failed(error)
        }
        if (!keepGoing()) {
            partial.delete()
            return Result.Cancelled
        }
        if (size > 0 && copied < size) {
            partial.delete()
            return Result.Short(size, copied)
        }
        try {
            // One rename that replaces: the file of that name is never gone
            // before the whole copy has its place.
            try {
                Files.move(partial.toPath(), destination.toPath(), StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE)
            } catch (_: AtomicMoveNotSupportedException) {
                Files.move(partial.toPath(), destination.toPath(), StandardCopyOption.REPLACE_EXISTING)
            }
        } catch (error: Throwable) {
            partial.delete()
            return Result.Failed(IOException("could not rename ${partial.name}: ${error.message}", error))
        }
        return Result.Done
    }
}
