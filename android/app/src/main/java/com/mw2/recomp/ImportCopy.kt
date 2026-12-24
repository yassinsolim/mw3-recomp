package com.mw2.recomp

import java.io.File
import java.io.InputStream

/**
 * The copy a cloud document is given before the runtime's installer can read
 * it (InstallActivity.importDocument): gigabytes, read from a stream that may
 * take many minutes, during which the system may end the app.
 *
 * The bytes go to [partial], beside the copy's own name, and take that name
 * only once the whole document is there. A copy the process did not live to
 * finish is then a ".part" file that nothing reads and that the next import
 * removes ([clearPartials]), not a file of the right name, partly written,
 * that stays in the import folder until some later install succeeds and
 * that takes the very space a second try needs.
 */
object ImportCopy {
    const val PARTIAL = ".part"

    /** Where the copy to [destination] is written until it is whole. */
    fun partial(destination: File): File = File(destination.parentFile, destination.name + PARTIAL)

    /**
     * Removes from [folder] the partial copies that an earlier process left:
     * called only when no copy of this process is running.
     */
    fun clearPartials(folder: File) {
        folder.listFiles()?.filter { it.isFile && it.name.endsWith(PARTIAL) }?.forEach { it.delete() }
    }

    /**
     * The space a copy to [destination] has, with [free] bytes free on its
     * drive: the copy replaces what is already there under its name, or
     * half-written beside it, so that space is its too.
     */
    fun room(free: Long, destination: File): Long {
        var room = free
        if (destination.isFile) room += destination.length()
        val partial = partial(destination)
        if (partial.isFile) room += partial.length()
        return room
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
     * far. Nothing is left under either name unless the result is [Result.Done].
     */
    fun copy(input: InputStream, destination: File, size: Long, keepGoing: () -> Boolean, progress: (Long) -> Unit = {}): Result {
        val partial = partial(destination)
        var copied = 0L
        try {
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
        destination.delete()
        if (!partial.renameTo(destination)) {
            partial.delete()
            return Result.Failed(java.io.IOException("could not rename ${partial.name}"))
        }
        return Result.Done
    }
}
