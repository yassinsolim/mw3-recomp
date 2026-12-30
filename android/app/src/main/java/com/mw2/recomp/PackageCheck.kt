package com.mw2.recomp

import java.io.InputStream
import java.security.MessageDigest
import java.util.Locale

/**
 * What Add DLC makes of a file before the game is given it (docs/dlc.md).
 *
 * The game's own answer to a package it cannot use is a notice that an
 * installed content pack is corrupt and has to be deleted, with nothing to
 * say which or why, and only Exit below it. So everything a copy can do to a
 * package is looked for here, and said in a sentence that names the file: a
 * file that is no package, one of another game or of another kind, one whose
 * header or blocks are not what the console hashed, one that stops before
 * its end. A package says all of that about itself: its SHA-1 of its header
 * (0x32C, over everything from the content type on), how many blocks it has
 * (0x395), and a SHA-1 of every block in the hash table before the block's
 * group (tools/stfs.py has the layout; only the read-only kind, LIVE and
 * PIRS, is a downloaded package). Its signature is the console maker's and
 * is not checked: no key of theirs is in the app.
 *
 * The runtime checks the header and the length again at every start
 * (runtime/kernel/volume.cpp), and gives each executable the packages it
 * can use (runtime/kernel/content_route.h). The blocks are checked here
 * alone, as the file is copied: it is read once anyway.
 */
object PackageCheck {
    private const val BLOCK = 0x1000
    private const val PER_TABLE = 0xAA
    private const val PER_LEVEL1 = 0x70E4
    private const val FIRST_BLOCK = 0xC000L
    private const val TABLE_ENTRY = 0x18
    private const val DIGEST = 20

    /** Where the header ends and the first hash table begins: what [header] is given. */
    const val HEADER = 0xB000

    private const val CONTENT = 0x00000002
    private const val UPDATE = 0x000B0000

    /**
     * What is wrong with a file, each with its own sentence (strings.xml, dlc_check_*).
     * [DAMAGED] is a header that is not what its hash says, [DAMAGED_BLOCK] a
     * whole header with a block behind it that is not.
     * [WRONG_UPDATE] is a title update of another number than the one the game
     * needs, [UNNEEDED_UPDATE] one for a game that needs none, and [OLDER_UPDATE]
     * an update of the game's that is known to be an older one than the app is
     * built for, which the number cannot tell (UpdateNeeds). [UNREADABLE] is a
     * file that cannot be opened or read: it may be a package, and is not told
     * as a file that is none.
     */
    enum class Problem {
        NOT_A_PACKAGE, UNREADABLE, OTHER_GAME, OTHER_KIND, DAMAGED, DAMAGED_BLOCK, INCOMPLETE, WRONG_UPDATE, UNNEEDED_UPDATE, OLDER_UPDATE
    }

    /**
     * A file's own account of itself: [problem] null for a whole package of
     * this game. [name] is what the console shows, [bytes] what the package
     * says it is long and [titleId] whose it is, where it got that far.
     * [detail] is, for a file with a problem, the check that failed and the
     * values it was given, for the log and in English as the log is. It has
     * nothing of the player's or the console's: no path, no file name, and
     * nothing of the licences or ids a header holds.
     */
    data class Header(
        val problem: Problem?, val name: String = "", val update: Boolean = false, val version: Int = 0,
        val blocks: Int = 0, val bytes: Long = 0, val titleId: Int = 0, val detail: String = "",
    )

    /** Where data block [number] is in the file: the hash tables sit between them. */
    fun offset(number: Int): Long {
        var tables = 0
        if (number >= PER_TABLE) tables += number / PER_TABLE + 1
        if (number >= PER_LEVEL1) tables += number / PER_LEVEL1 + 1
        return FIRST_BLOCK + (number + tables).toLong() * BLOCK
    }

    /** How long a package of [blocks] data blocks is: to the end of its last block (the header only for none). */
    fun length(blocks: Int): Long = if (blocks > 0) offset(blocks - 1) + BLOCK else HEADER.toLong()

    private fun word(bytes: ByteArray, at: Int) = (0 until 4).fold(0) { value, i -> (value shl 8) or (bytes[at + i].toInt() and 0xFF) }

    private fun hex(bytes: ByteArray) = bytes.joinToString("") { "%02x".format(Locale.US, it) }

    private fun headerHash(head: ByteArray): ByteArray =
        MessageDigest.getInstance("SHA-1").apply { update(head, 0x344, HEADER - 0x344) }.digest()

    private fun storedHeaderHash(head: ByteArray): ByteArray = head.copyOfRange(0x32C, 0x32C + DIGEST)

    /**
     * Reads [head], the file's first [HEADER] bytes or all of a shorter
     * file, of a file [size] bytes long (0 when its length is not known):
     * for the game [titleId], which takes its title update's package or not.
     * A title update of another number than the game needs, or for a game
     * that needs none, is a problem of its own (UpdateNeeds), told with its
     * [Header.version]. A problem comes with its [Header.detail].
     */
    fun header(head: ByteArray, size: Long, titleId: Int, takesUpdate: Boolean): Header {
        val found = judged(head, size, titleId, takesUpdate)
        return if (found.problem == null) found else found.copy(detail = account(head, size, found.problem))
    }

    private fun judged(head: ByteArray, size: Long, titleId: Int, takesUpdate: Boolean): Header {
        if (head.size < 4) return Header(Problem.NOT_A_PACKAGE)
        val magic = String(head, 0, 4, Charsets.ISO_8859_1)
        if (magic != "LIVE" && magic != "PIRS") return Header(Problem.NOT_A_PACKAGE)
        // It began as a package and stops inside its own header.
        if (head.size < HEADER) return Header(Problem.INCOMPLETE)
        // One hash table per group is the read-only layout; a console-signed
        // package is a save or a profile and no content.
        if (((word(head, 0x340) + 0xFFF) and 0xF000) shr 12 != 0xB) return Header(Problem.NOT_A_PACKAGE)
        val name = String(head, 0x411, 0x100, Charsets.UTF_16BE).substringBefore('\u0000')
        if (!headerHash(head).contentEquals(storedHeaderHash(head))) return Header(Problem.DAMAGED, name)
        val type = word(head, 0x344)
        val title = word(head, 0x360)
        if (title != titleId) return Header(Problem.OTHER_GAME, name, titleId = title)
        if (type == UPDATE) {
            val version = word(head, 0x358)
            if (!takesUpdate) return Header(Problem.UNNEEDED_UPDATE, name, true, version, titleId = title)
            // By the number the package says it is: in its version, or for a game whose version says none in its name.
            if (UpdateNeeds.verdict(title.toLong() and 0xFFFFFFFFL, version, name) is UpdateNeeds.Verdict.Wrong) {
                return Header(Problem.WRONG_UPDATE, name, true, version, titleId = title)
            }
            // The right number is no proof: every update of Black Ops III says 5. An older one that is known is told by its length.
            val count = word(head, 0x395)
            if (UpdateNeeds.older(title.toLong() and 0xFFFFFFFFL, count) != null) {
                return Header(Problem.OLDER_UPDATE, name, true, version, count, length(count), title)
            }
        } else if (type != CONTENT) {
            return Header(Problem.OTHER_KIND, name, titleId = title)
        }
        val blocks = word(head, 0x395)
        val bytes = length(blocks)
        val problem = if (size in 1 until bytes) Problem.INCOMPLETE else null
        return Header(problem, name, type == UPDATE, word(head, 0x358), blocks, bytes, title)
    }

    /** The check that [head] failed, [problem], and the values it was made of: [Header.detail]. */
    private fun account(head: ByteArray, size: Long, problem: Problem): String {
        val there = if (size > 0) "the file is $size bytes long" else "the file's length is not known"
        if (head.size < 4) return "check failed: magic (the file has ${head.size} bytes to read; $there)"
        val magic = String(head, 0, 4, Charsets.ISO_8859_1)
        if (magic != "LIVE" && magic != "PIRS") {
            return "check failed: magic (it begins with ${hex(head.copyOf(4))}, not LIVE or PIRS; $there)"
        }
        if (head.size < HEADER) return "check failed: length ($magic, but it ends after ${head.size} bytes, inside its header of $HEADER; $there)"
        val check = when (problem) {
            Problem.NOT_A_PACKAGE -> "header size"
            Problem.DAMAGED -> "header hash"
            Problem.OTHER_GAME -> "title"
            Problem.OTHER_KIND -> "content type"
            Problem.INCOMPLETE -> "length"
            else -> "title update"
        }
        val blocks = word(head, 0x395)
        return "check failed: $check ($magic, header size 0x%X, header SHA-1 stored %s computed %s, title %08X, type %08X, version %08X, %s blocks, %d bytes by its header; %s)"
            .format(
                Locale.US, word(head, 0x340), hex(storedHeaderHash(head)), hex(headerHash(head)), word(head, 0x360), word(head, 0x344),
                word(head, 0x358), Integer.toUnsignedString(blocks), length(blocks), there,
            )
    }

    /**
     * Why a file could not be read, for the log: the exception's kind and
     * the system's error name when its message has one (EACCES, ENOSPC).
     * Never the message itself, which has the file's path.
     */
    fun failure(error: Exception): String =
        listOfNotNull(error.javaClass.simpleName, errno.find(error.message.orEmpty())?.groupValues?.get(1)).joinToString(" ")

    private val errno = Regex("""failed: (E[A-Z0-9]+)\b""")

    /**
     * What the file that [open] gives says it is: [header] of its first
     * [HEADER] bytes, or [Problem.UNREADABLE] when it cannot be opened (null
     * is that too) or read that far. A file that cannot be read says nothing
     * of what is in it, so it is not told as one that is no package.
     */
    fun header(open: () -> InputStream?, size: Long, titleId: Int, takesUpdate: Boolean): Header {
        var have = 0
        val head = try {
            val input = open() ?: return Header(Problem.UNREADABLE, detail = "check failed: opening the file (nothing was given to read)")
            input.use {
                val bytes = ByteArray(HEADER)
                while (have < bytes.size) {
                    val read = it.read(bytes, have, bytes.size - have)
                    if (read <= 0) break
                    have += read
                }
                bytes.copyOf(have)
            }
        } catch (error: Exception) {
            return Header(Problem.UNREADABLE, detail = "check failed: reading the file (${failure(error)} after $have bytes)")
        }
        return header(head, size, titleId, takesUpdate)
    }

    /**
     * Whether the file already in the dlc folder, [there] bytes long, is the
     * package of [size] bytes that is being added, so that it is not copied
     * again: the same length, a header that says it is a whole package of
     * this game ([found], looked at only when the lengths agree), and every
     * block of it what its hash says ([whole], read only when the header
     * is right: the file is read to its end). A file of the right length
     * that is not one, or cannot be read, or has a block that broke, is a
     * copy that broke or a file put there by hand: Add DLC replaces it.
     */
    fun kept(size: Long, there: Long, whole: () -> Boolean = { true }, found: () -> Header): Boolean =
        there == size && found().problem == null && whole()

    /**
     * The package that [open] gives, of [blocks] data blocks by its header,
     * read to its end against its own hashes ([Blocks.whole] says whether
     * it is whole). Null when it cannot be opened or read, which [failed]
     * is told the reason of, or [cancelled] says to stop; [progress] is told
     * the bytes read so far, a megabyte at a time.
     */
    fun readBlocks(
        open: () -> InputStream?, blocks: Int, cancelled: () -> Boolean = { false }, failed: (String) -> Unit = {}, progress: (Long) -> Unit = {},
    ): Blocks? {
        val check = Blocks(blocks)
        var done = 0L
        try {
            val input = open()
            if (input == null) {
                failed("nothing was given to read")
                return null
            }
            input.use {
                val buffer = ByteArray(1 shl 20)
                while (true) {
                    if (cancelled()) return null
                    val read = it.read(buffer)
                    if (read <= 0) break
                    check.feed(buffer, 0, read)
                    done += read
                    progress(done)
                }
            }
        } catch (error: java.io.IOException) {
            failed("${failure(error)} after $done bytes")
            return null
        }
        return check
    }

    /**
     * A package's blocks against the hashes it keeps of them, as the file
     * goes by from its first byte: each group's hash table is the block
     * before the group, so one pass is enough. [whole] says, at the end,
     * whether every block was there and was what its hash says, and
     * [detail] which was not.
     */
    class Blocks(private val blocks: Int) {
        private val digest = MessageDigest.getInstance("SHA-1")
        private val block = ByteArray(BLOCK)
        private var filled = 0
        private var at = 0L                 // where the block being filled starts in the file
        private var next = 0                // the data block expected next
        private var table = ByteArray(0)    // the hash table of its group
        private var tableAt = offset(0) - BLOCK
        private var bad = 0                 // blocks that are not what their hash says
        private var firstBad = ""           // the first of them, for the log

        /**
         * Blocks that are all zeros where their hash says otherwise: a part
         * of the file that never arrived (a download keeps the full length
         * from its start), and no change someone made to it.
         */
        var missing = 0
            private set

        fun feed(bytes: ByteArray, offset: Int, length: Int) {
            var from = offset
            val end = offset + length
            while (from < end) {
                val take = minOf(end - from, BLOCK - filled)
                System.arraycopy(bytes, from, block, filled, take)
                filled += take
                from += take
                if (filled == BLOCK) {
                    took(block)
                    at += BLOCK
                    filled = 0
                }
            }
        }

        /** One block of the file, as it lies at [at]: a group's hash table, a data block, or neither. */
        private fun took(bytes: ByteArray) {
            if (next >= blocks) return
            if (at == tableAt) {
                table = bytes.copyOf()
            } else if (at == offset(next)) {
                val entry = (next % PER_TABLE) * TABLE_ENTRY
                val hash = digest.digest(bytes)
                if (table.size != BLOCK || (0 until DIGEST).any { hash[it] != table[entry + it] }) {
                    val zeros = bytes.all { it.toInt() == 0 }
                    if (zeros) missing++
                    if (bad++ == 0) {
                        val stored = if (table.size == BLOCK) hex(table.copyOfRange(entry, entry + DIGEST)) else "nothing"
                        firstBad = "the first is block $next at 0x%X, SHA-1 stored %s computed %s%s".format(
                            Locale.US, at, stored, hex(hash), if (zeros) ", all zeros" else "",
                        )
                    }
                }
                next++
                if (next % PER_TABLE == 0) tableAt = offset(next) - BLOCK
            }
        }

        /** Whether the file that went by was the whole package, undamaged. */
        val whole: Boolean
            get() = bad == 0 && next == blocks

        /** For a file that is not [whole], the check that failed and its values, as [Header.detail] has them. */
        val detail: String
            get() = listOfNotNull(
                if (next < blocks) "check failed: length (it ends after $next of $blocks blocks, ${at + filled} of ${length(blocks)} bytes)" else null,
                if (bad > 0) {
                    "check failed: block hash ($bad of $next blocks are not what their hash says" +
                        (if (missing > 0) ", $missing of them all zeros" else "") + "; $firstBad)"
                } else null,
            ).joinToString(", ")
    }
}
