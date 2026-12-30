package com.mw2.recomp

import android.content.Context
import android.net.Uri
import android.provider.DocumentsContract
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.nio.file.Files
import java.nio.file.StandardCopyOption
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * A player's own downloadable content (docs/dlc.md): the map packs, and for
 * Advanced Warfare and Black Ops III the title update they need, and for
 * Call of Duty 4 the title update its multiplayer may be played as, each one
 * file as the console keeps it on its hard disk, copied into the dlc folder
 * beside the game folder, where the game looks for a title's content
 * (runtime/kernel/content.cpp) and where Advanced Warfare's install disc's
 * two packages already are. The files are the player's; the app brings none
 * and fetches none.
 */
object Dlc {
    private val TITLE_ID = Title.titleId.toInt()

    /** The game's folder on the console's hard disk, below Content\0000000000000000. */
    val consoleFolder: String = "%08X".format(Locale.US, Title.titleId)

    /** What the app installs itself, from Advanced Warfare's install disc: not a pack the player added. */
    private val installDisc = Title.installDiscPackages.toSet()

    /**
     * Whether this game is played as its title update makes it, once the
     * player has the update's package: Advanced Warfare, Call of Duty 4
     * (its multiplayer, as title update 4 makes it; docs/title-updates.md),
     * World at War (both its executables, as title update 7 makes them),
     * and Black Ops III, which is nothing else (TitleUpdate.required). The
     * others play the disc's executables, which read the packs themselves.
     */
    val takesUpdate: Boolean = (Title.isAw && !Title.isGhosts) || Title.isCod4 || Title.isWaw || Title.isBo3 || Title.isBo2

    /**
     * How many Compatibility Packs the updated game asks for: Advanced
     * Warfare's title update 17 is the game's last and wants all six, Black
     * Ops III's title update 5 the first two (with the first alone its
     * multiplayer asks to download required content; a third it looks for
     * and does without). Each is a package with the marker
     * `dlccompat<n>.id` at its root, which is what the title tells it by
     * (docs/dlc.md); the name the console shows is another in another
     * language. Call of Duty 4 has no such packs: its title update 4
     * carries what it adds (patch_mp.ff), as World at War's title update 7
     * does.
     */
    private val COMPATIBILITY_PACKS = if (Title.isBo3) 2 else if (Title.isCod4 || Title.isWaw || Title.isBo2) 0 else 6

    /** A content package of this game: its name as the console shows it, and whether it is the title update. */
    class Header(val name: String, val update: Boolean)

    /** A package in the dlc folder. */
    class Package(val file: File, val header: Header)

    /**
     * Whether this game's app takes its player's packs: where it does not,
     * neither the setup nor the main screen asks for them (Setup.afterBuild).
     */
    // Black Ops' port plays the disc alone (docs/BO1-BRINGUP.md), and so does
    // Ghosts' in the app: the runtime mounts its packs, but no pack was here
    // to show that the disc's version plays one (docs/dlc.md). World at War's
    // packs are for its title update 7, which the player adds with them; no
    // pack was here to be tried, and the packs' screen says so.
    val offered: Boolean = !Title.isBo1 && !Title.isGhosts

    /** The dlc folder: beside the game folder, wherever that is. */
    fun folder(context: Context): File {
        val game = Prefs(context).gameDirectory.ifEmpty { File(context.getExternalFilesDir(null) ?: context.filesDir, "game").absolutePath }
        return File(File(game).absoluteFile.parentFile, "dlc")
    }

    /**
     * What a file says it is (PackageCheck), by the stream [open] gives of a
     * file [size] bytes long, 0 when that is not known: a file that cannot
     * be opened or read is [PackageCheck.Problem.UNREADABLE], not a file
     * that is no package.
     */
    private fun check(open: () -> InputStream?, size: Long): PackageCheck.Header = PackageCheck.header(open, size, TITLE_ID, takesUpdate)

    private fun check(file: File): PackageCheck.Header = check({ file.inputStream() }, file.length())

    /** A package of this game's downloadable content or its title update, whole by its own account: null for anything else. */
    private fun header(file: File): Header? = check(file).let { if (it.problem == null) Header(it.name, it.update) else null }

    /**
     * What is wrong with a file, in one sentence that names it: by the name
     * the console shows, which its header has, or else by [file]'s.
     */
    fun sentence(context: Context, file: String, found: PackageCheck.Header): String {
        val name = found.name.ifEmpty { file }
        return when (found.problem) {
            PackageCheck.Problem.DAMAGED -> context.getString(R.string.dlc_check_damaged, name)
            PackageCheck.Problem.DAMAGED_BLOCK -> context.getString(R.string.dlc_check_block_source, name)
            PackageCheck.Problem.INCOMPLETE -> context.getString(R.string.dlc_check_incomplete, name)
            PackageCheck.Problem.OTHER_GAME -> context.getString(R.string.dlc_check_other_game, name, "%08X".format(found.titleId))
            PackageCheck.Problem.OTHER_KIND -> context.getString(R.string.dlc_check_other_kind, name)
            // A title update of another number than the one this game needs, or for a game that needs none (UpdateNeeds).
            PackageCheck.Problem.WRONG_UPDATE, PackageCheck.Problem.UNNEEDED_UPDATE ->
                UpdateNeeds.message(Title.titleId, name, found.version)?.let { UpdateNeeds.text(context, it) }
                    ?: context.getString(R.string.dlc_check_other_kind, name)
            // An update that is known to be an older one of the game's than the app is built for (UpdateNeeds.older).
            PackageCheck.Problem.OLDER_UPDATE ->
                UpdateNeeds.olderMessage(Title.titleId, name, found.blocks)?.let { UpdateNeeds.text(context, it) }
                    ?: context.getString(R.string.dlc_check_other_kind, name)
            PackageCheck.Problem.UNREADABLE -> context.getString(R.string.dlc_check_unreadable, name)
            PackageCheck.Problem.NOT_A_PACKAGE, null -> context.getString(R.string.dlc_check_not_a_package, name)
        }
    }

    private fun candidates(context: Context): List<File> =
        folder(context).listFiles().orEmpty().filter { it.isFile && it.name !in installDisc && !it.name.endsWith(".part") }

    /** The app's own record of the files it refused, with the check and the values: a part of what Share sends (LogSummary.whole). */
    const val LOG = "dlc.log"

    /** How much of [LOG] a share carries; the file is cut back to it when it is twice as long. */
    const val LOG_MOST = 8_000

    /** How many files that are none of this game's packages one Add DLC writes a line of: a console's whole folder has hundreds. */
    private const val OTHERS_MOST = 10

    /** Lines [logOnce] has seen this run: the screens ask what is wrong again every second or two. */
    private val logged = HashSet<String>()

    /** Empties the record (Settings > Clear logs); what is still wrong in the folder is written down again when it is next looked at. */
    fun clearLog(context: Context) {
        synchronized(logged) {
            logged.clear()
            File(context.filesDir, LOG).delete()
        }
    }

    private fun log(context: Context, line: String) = synchronized(logged) {
        try {
            val file = File(context.filesDir, LOG)
            if (file.length() > 2 * LOG_MOST) file.writeText(file.readTextTail(LOG_MOST).substringAfter('\n'))
            file.appendText("${SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(Date())} dlc: $line\n")
        } catch (_: IOException) {
            // The record is for a bug report; a store that cannot take a line is told where it stops a copy.
        }
    }

    /**
     * [log], for what a file in the folder is found to be at every start of
     * the app and of the game: not again while the record still has the line,
     * or a few starts would push what Add DLC wrote out of a share.
     */
    private fun logOnce(context: Context, line: String) = synchronized(logged) {
        if (logged.add(line) && " dlc: $line\n" !in File(context.filesDir, LOG).readTextTail(3 * LOG_MOST)) log(context, line)
    }

    /** The names a console gives its packages: a hash with its end, or a title update's. */
    private val consoleName = Regex("(?:[0-9a-f]{40,42}|tu[0-9a-f]{8}_[0-9a-f]{8})", RegexOption.IGNORE_CASE)

    /**
     * A file as [LOG] names it: by the name its header has ([shown]) and by
     * its own when that is a console's. Any other name is the player's, and
     * the record is one that is shared.
     */
    private fun logName(file: String, shown: String): String {
        val own = if (consoleName.matches(file)) file else "a file not named as a console names it"
        val title = shown.filterNot { it.isISOControl() }.take(60)
        return if (title.isEmpty()) own else "\"$title\" ($own)"
    }

    private val unreadableCache = HashMap<String, StfsPackage.Unreadable?>()

    /**
     * What the runtime would refuse of a package whose header is whole
     * (StfsPackage.unreadable), looked for once for each file as it is: the
     * walk reads the hash tables of a pack of two gigabytes.
     */
    private fun unreadable(file: File): StfsPackage.Unreadable? = synchronized(unreadableCache) {
        val key = "${file.path}:${file.length()}:${file.lastModified()}"
        if (unreadableCache.containsKey(key)) unreadableCache[key] else StfsPackage.unreadable(file).also { unreadableCache[key] = it }
    }

    private val integrityCache = HashMap<String, Boolean>()

    private fun integrityKey(file: File) = "${file.path}:${file.length()}:${file.lastModified()}"

    /**
     * What reading [file] to its end against its own hashes found
     * ([verify]): true when every block is what its hash says, false when one
     * is not, null while it has not been read as it is now (the path, the
     * length and the time are the key, so a file replaced is read again).
     */
    fun checked(file: File): Boolean? = synchronized(integrityCache) { integrityCache[integrityKey(file)] }

    /**
     * Reads the package [file] to its end against the hashes it keeps of its
     * blocks, which the header's check does not: a file of the right length
     * with a good header and a block that broke (a copy that was cut and
     * resumed, a card that failed) passed it. Two gigabytes for a map pack, so
     * off the main thread; the verdict is kept for the file as it is, and said
     * in the record a share carries ([LOG]). Null when it cannot be read, is not
     * a whole package by its header, or [cancelled] says to stop. [progress]
     * is told the bytes read so far.
     */
    fun verify(context: Context, file: File, cancelled: () -> Boolean = { false }, progress: (Long) -> Unit = {}): Boolean? {
        checked(file)?.let { return it }
        val found = check(file)
        if (found.problem != null) return null
        val key = integrityKey(file)
        val started = System.nanoTime()
        val name = logName(file.name, found.name)
        val blocks = PackageCheck.readBlocks(
            { file.inputStream() }, found.blocks, cancelled,
            failed = { logOnce(context, "in the dlc folder, $name: check failed: reading the file ($it)") }, progress = progress,
        ) ?: return null
        synchronized(integrityCache) { integrityCache[key] = blocks.whole }
        val what = if (blocks.whole) "every block is what its hash says" else blocks.detail
        log(context, "in the dlc folder, $name, ${file.length()} bytes: $what, read in ${(System.nanoTime() - started) / 1_000_000} ms")
        return blocks.whole
    }

    /** The packages in the dlc folder that have not been read against their hashes as they are now. */
    fun unchecked(context: Context): List<File> = installed(context).map { it.file }.filter { checked(it) == null }

    /** Why a package that [Add DLC] lists cannot be used, in English as the log is. */
    private fun reason(found: StfsPackage.Unreadable): String =
        if (found.file.isEmpty()) "its file table cannot be read" else "${found.file} ends past the end of the package"

    /**
     * A package that is listed, and whose header and blocks are whole, that
     * the game still cannot use: the runtime opens it as it opens each one
     * at every start and passes it over. The game's own notice for a pack it
     * was not given is that required content was added to its downloads, so
     * this says which pack and why.
     */
    private fun unusable(context: Context, name: String, found: StfsPackage.Unreadable): String =
        context.getString(
            R.string.dlc_unusable, name,
            if (found.file.isEmpty()) context.getString(R.string.dlc_unusable_table)
            else context.getString(R.string.dlc_unusable_file, found.file),
        )

    /**
     * What in the dlc folder the game is not given, each with its sentence:
     * a file put there by hand or by a copy that broke, which the game
     * would call a corrupt content pack, and the older of two copies of one
     * pack (the runtime takes the newer: runtime/kernel/content_route.h).
     * Also a pack that [verify] found a block of that is not what its hash
     * says: the game is still given that one (its header is whole), and it
     * is said so that the player adds it again and Add DLC replaces it.
     */
    fun refused(context: Context): List<String> {
        val said = ArrayList<String>()
        val packs = HashMap<String, Pair<String, Int>>()
        for (file in candidates(context).sortedBy { it.name }) {
            val found = check(file)
            if (found.problem != null) {
                logRefused(context, file, found)
                said.add(sentence(context, file.name, found))
                continue
            }
            val passedOver = unreadable(file)
            if (passedOver != null) {
                logOnce(context, "in the dlc folder, ${logName(file.name, found.name)}: ${reason(passedOver)}")
                said.add(unusable(context, found.name.ifEmpty { file.name }, passedOver))
                continue
            }
            if (checked(file) == false) {
                said.add(context.getString(R.string.dlc_check_block, found.name.ifEmpty { file.name }))
                continue
            }
            if (found.update) continue
            val marker = StfsPackage.rootFiles(file).firstOrNull { it.endsWith(".id", ignoreCase = true) }?.lowercase() ?: continue
            val other = packs[marker]
            if (other != null) said.add(context.getString(R.string.dlc_check_twice, if (found.version > other.second) other.first else found.name))
            if (other == null || found.version > other.second) packs[marker] = found.name to found.version
        }
        return said
    }

    private fun logRefused(context: Context, file: File, found: PackageCheck.Header) =
        logOnce(context, "in the dlc folder, refused ${logName(file.name, found.name)}: ${found.detail}")

    /**
     * What is said of the title updates in the dlc folder that are not the
     * one this game needs (UpdateNeeds): the number each is and the one
     * needed, by the package's own header, or that it is an older update the
     * app has a record of, with its length and the one the app needs. Empty
     * when there are none.
     */
    fun wrongUpdates(context: Context): List<String> =
        candidates(context).sortedBy { it.name }.mapNotNull { file ->
            check(file).takeIf { it.problem == PackageCheck.Problem.WRONG_UPDATE || it.problem == PackageCheck.Problem.OLDER_UPDATE }
                ?.let { sentence(context, file.name, it) }
        }

    /** The player's packages in the dlc folder, the title update first. */
    fun installed(context: Context): List<Package> =
        candidates(context)
            .mapNotNull { file -> header(file)?.let { Package(file, it) } }
            .sortedWith(compareBy({ !it.header.update }, { it.header.name }))

    /** Whether a title update's package is there: the map packs are for the game it makes. */
    fun hasUpdate(context: Context): Boolean = updates(context).isNotEmpty()

    /** The title update's packages: a console has one, a folder copied off two may have more. */
    fun updates(context: Context): List<File> = installed(context).filter { it.header.update }.map { it.file }

    /**
     * The Compatibility Packs that are not among [packages], by number. With
     * one missing the updated game shows only its notice that required
     * content was added to the console's downloads, and offers the main
     * menu: a download that never comes here, so the app says which to add.
     * Advanced Warfare's alone: the other games have no such packs, and
     * Modern Warfare 2's Add DLC told a player with one map pack that six
     * packs of another game were missing.
     */
    fun missingCompatibilityPacks(packages: List<Package>): List<Int> {
        if (!takesUpdate) return emptyList()
        // Those the runtime can open: a pack it passes over is not one the game is given.
        val markers = packages.filterNot { it.header.update || unreadable(it.file) != null }
            .flatMapTo(HashSet<String>()) { StfsPackage.rootFiles(it.file) }
        return (1..COMPATIBILITY_PACKS).filter { "dlccompat$it.id" !in markers }
    }

    /** [missing] as the player reads it: each pack by the name the console lists it under. */
    fun compatibilityPackNames(context: Context, missing: List<Int>): String =
        missing.joinToString(", ") { context.getString(R.string.dlc_compatibility_pack, it) }

    /** What is in the dlc folder, for the log a player shares: in English, as the log is. */
    fun describe(context: Context): String {
        val packages = installed(context)
        // The files there that are not among them: a list of the others alone reads as if these had never been added.
        val refused = candidates(context).mapNotNull { file -> check(file).takeIf { it.problem != null }?.let { file to it } }
        refused.forEach { (file, found) -> logRefused(context, file, found) }
        val not = if (refused.isEmpty()) "" else "; refused: ${refused.size} (why is in $LOG)"
        if (packages.isEmpty()) return "none$not"
        val count = "${packages.count { !it.header.update }} packages"
        // The packages the runtime passes over, whatever the game: the log says which and why.
        val passed = packages.mapNotNull { item -> unreadable(item.file)?.let { "${item.header.name.ifEmpty { item.file.name }} (${reason(it)})" } }
            .let { if (it.isEmpty()) "" else "; unusable: " + it.joinToString(", ") }
        // The games whose packs are read by the disc's executables alone have no update to speak of.
        if (!takesUpdate) return count + passed + not
        val missing = missingCompatibilityPacks(packages)
        return "$count and " +
            (if (packages.any { it.header.update }) "the title update" else "no title update") +
            (if (missing.isEmpty()) "" else "; not here: " + missing.joinToString(", ") { "Compatibility Pack $it" }) + passed + not
    }

    /** One document the player chose: where it is, its name and its size. */
    class Source(val uri: Uri, val name: String, val size: Long)

    /** Every file under a folder the player chose (the system's picker gives a tree), folders within it too. */
    fun filesUnder(context: Context, tree: Uri): List<Source> {
        val found = ArrayList<Source>()
        val pending = ArrayDeque(listOf(DocumentsContract.getTreeDocumentId(tree)))
        val columns = arrayOf(
            DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME,
            DocumentsContract.Document.COLUMN_MIME_TYPE, DocumentsContract.Document.COLUMN_SIZE,
        )
        while (pending.isNotEmpty()) {
            val children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, pending.removeFirst())
            context.contentResolver.query(children, columns, null, null, null)?.use { rows ->
                while (rows.moveToNext()) {
                    val id = rows.getString(0)
                    if (rows.getString(2) == DocumentsContract.Document.MIME_TYPE_DIR) pending.add(id)
                    else found.add(Source(DocumentsContract.buildDocumentUriUsingTree(tree, id), rows.getString(1).orEmpty(), rows.getLong(3)))
                }
            }
        }
        return found
    }

    /** A file the player chose by itself. */
    fun single(context: Context, uri: Uri): Source {
        var name = uri.lastPathSegment.orEmpty().substringAfterLast('/')
        var size = 0L
        context.contentResolver.query(
            uri, arrayOf(DocumentsContract.Document.COLUMN_DISPLAY_NAME, DocumentsContract.Document.COLUMN_SIZE), null, null, null,
        )?.use { rows ->
            if (rows.moveToFirst()) {
                name = rows.getString(0) ?: name
                size = rows.getLong(1)
            }
        }
        return Source(uri, name, size)
    }

    /** A map pack [add] did not keep for its blocks' hashes alone, by the [name] it is shown under. */
    class Damaged(val source: Source, val name: String)

    /**
     * What [add] did with the files it was given: [refused] has a sentence for
     * each package that was not kept, and [repaired] names those of [copied]
     * that took the place of a copy already there that was damaged (a block
     * of it was not what its hash says, or it could not be read). [damaged]
     * are those of the refused that the game would open all the same: the
     * player may have them added as they are ([add]'s keepDamaged).
     */
    class Added(
        val copied: List<String>, val already: Int, val notPackages: Int, val refused: List<String>,
        val repaired: List<String> = emptyList(), val damaged: List<Damaged> = emptyList(),
    )

    /**
     * Copies those of [sources] that are this game's packages into the dlc
     * folder, each under the name it has (the console's) and through a
     * temporary one, so a file there is a file copied whole. Each is
     * checked first by its header and then, as it is copied, block by block
     * against its own hashes (PackageCheck): one that is damaged or stops
     * short is not kept, and [Added.refused] says so. One of the same name
     * and size that is a whole package, by its header and by every block of
     * it against its own hashes (verify: it is read to its end, once for a
     * file as it is), is left as it is, any other is replaced by the copy.
     * [progress] is told the bytes copied of the
     * bytes there are; [cancelled] ends it between blocks. Throws an
     * [IOException] that says what went wrong. What was refused is in [LOG]
     * with the check and its values, and what came of the whole in one line.
     *
     * [keepDamaged] is the player's answer to [Added.damaged]: a map pack
     * with a block that is not what its hash says is kept then. The runtime
     * checks a header's hash and the file table and no block's
     * (runtime/kernel/volume.cpp, OpenPackage), so it opens such a pack.
     * Everything it would refuse is refused here still, and so are a title
     * update (the game code is built from it) and a pack with a part that
     * never arrived.
     */
    fun add(
        context: Context, sources: List<Source>, progress: (Long, Long) -> Unit, cancelled: () -> Boolean, keepDamaged: Boolean = false,
    ): Added {
        val folder = folder(context)
        if (!folder.isDirectory && !folder.mkdirs()) throw IOException("the dlc folder could not be made: $folder")
        val refused = ArrayList<String>()
        val packages = ArrayList<Pair<Source, PackageCheck.Header>>()
        var notPackages = 0
        var others = 0
        for (source in sources) {
            val found = check({ context.contentResolver.openInputStream(source.uri) }, source.size)
            when (found.problem) {
                null -> packages.add(source to found)
                // A folder off a console holds much that is no package: saves, pictures, a profile.
                PackageCheck.Problem.NOT_A_PACKAGE -> notPackages++
                else -> refused.add(sentence(context, source.name, found))
            }
            val another = when (found.problem) {
                null -> continue
                PackageCheck.Problem.NOT_A_PACKAGE, PackageCheck.Problem.OTHER_GAME, PackageCheck.Problem.OTHER_KIND -> true
                else -> false
            }
            if (!another || others++ < OTHERS_MOST) log(context, "add: refused ${logName(source.name, found.name)}: ${found.detail}")
        }
        // One already there is left as it is only when it is a whole package: by its header, and by every block of it against its own hashes (the file is read to its end, once for a file as it is). A file of the right length that is none, or cannot be read, or has a block that broke, is copied again over it.
        val damaged = HashSet<String>()
        val wanted = packages.filter { (source, found) ->
            val there = File(folder, safeName(source.name))
            !PackageCheck.kept(
                source.size, if (there.isFile) there.length() else -1L,
                whole = { (verify(context, there, cancelled) == true).also { whole -> if (!whole) damaged.add(found.name.ifEmpty { source.name }) } },
            ) { check(there) }
        }
        val total = needed(wanted.map { (source, found) -> source.size to found.bytes })
        val room = room(folder.usableSpace, wanted.map { File(folder, safeName(it.first.name)) })
        if (total > room) {
            throw IOException(context.getString(R.string.dlc_no_room, total / 1e9, room / 1e9))
        }
        var done = 0L
        val copied = ArrayList<String>()
        val offered = ArrayList<Damaged>()
        val repaired = ArrayList<String>()
        val buffer = ByteArray(1 shl 20)
        for ((source, found) in wanted) {
            val target = File(folder, safeName(source.name))
            val partial = File(target.path + ".part")
            var length = 0L
            try {
                val input = context.contentResolver.openInputStream(source.uri) ?: throw IOException("${source.name} could not be opened")
                val blocks = PackageCheck.Blocks(found.blocks)
                input.use {
                    partial.outputStream().use { output ->
                        while (true) {
                            if (cancelled()) throw IOException(context.getString(R.string.dlc_cancelled))
                            val read = input.read(buffer)
                            if (read <= 0) break
                            output.write(buffer, 0, read)
                            blocks.feed(buffer, 0, read)
                            length += read
                            done += read
                            progress(done, total)
                        }
                    }
                }
                val name = found.name.ifEmpty { source.name }
                var kept = blocks.whole
                if (!kept) {
                    val problem = if (length < found.bytes) PackageCheck.Problem.INCOMPLETE else PackageCheck.Problem.DAMAGED_BLOCK
                    val opens = problem == PackageCheck.Problem.DAMAGED_BLOCK && !found.update && blocks.missing == 0 &&
                        StfsPackage.unreadable(partial) == null
                    kept = opens && keepDamaged
                    if (kept) {
                        log(context, "add: kept ${logName(source.name, found.name)} though it is damaged or modified, as the player chose, $length bytes copied: ${blocks.detail}")
                    } else {
                        refused.add(sentence(context, source.name, PackageCheck.Header(problem, found.name)))
                        if (opens) offered.add(Damaged(source, name))
                        log(context, "add: refused ${logName(source.name, found.name)}, $length bytes copied: ${blocks.detail}")
                        continue
                    }
                }
                Files.move(partial.toPath(), target.toPath(), StandardCopyOption.REPLACE_EXISTING)
                // Read whole just now: the DLC screen need not read it again to say what it is.
                synchronized(integrityCache) { integrityCache[integrityKey(target)] = blocks.whole }
                copied.add(name)
                if (blocks.whole && name in damaged) repaired.add(name)
            } catch (error: Exception) {
                if (!cancelled()) {
                    log(context, "add: the copy of ${logName(source.name, found.name)} stopped: ${PackageCheck.failure(error)} after $length of ${found.bytes} bytes")
                }
                throw error
            } finally {
                partial.delete()
            }
        }
        val already = packages.size - wanted.size
        log(context, "add: ${sources.size} files chosen: ${copied.size} kept, $already already there, ${refused.size} refused, $notPackages no packages")
        TitleUpdate.refresh(context)
        return Added(copied, already, notPackages, refused, repaired, offered)
    }

    /**
     * The space the copies to [targets] have, with [free] bytes free in the
     * dlc folder: each copy is written over its own ".part" file, which a
     * copy the system ended mid-way leaves there, so that space is theirs
     * too, once for each name. A file already under a target's name is not:
     * it stays until its copy is whole.
     */
    fun room(free: Long, targets: List<File>): Long =
        free + targets.distinct().sumOf { File(it.path + ".part").let { partial -> if (partial.isFile) partial.length() else 0L } }

    /**
     * The bytes copies of packages need, from each one's size as its
     * provider gave it and as its own header says: a provider that gives no
     * size (0) would otherwise have its package counted as nothing, the
     * check pass, and the drive fill part-way through the copies.
     */
    fun needed(sizes: List<Pair<Long, Long>>): Long = sizes.sumOf { (size, header) -> if (size > 0) size else header }

    /** A document's name as a file's: the console's names are letters and digits, and nothing else is let through as a path. */
    private fun safeName(name: String): String = name.substringAfterLast('/').substringAfterLast('\\').ifEmpty { "package" }

    /** Removes one of the player's packages. */
    fun remove(context: Context, item: Package) {
        item.file.delete()
        TitleUpdate.refresh(context)
    }

    /** A level in one of the player's packages which the disc's menus have no entry for: what `map` loads, and its name. */
    class Level(val level: String, val name: String)

    /** The names the game gave its packs' multiplayer maps, which their Survival maps are played on (runtime/mw3_dlc_maps.cpp). */
    private val mapNames = mapOf(
        "mp_italy" to "Piazza", "mp_park" to "Liberation", "mp_overwatch" to "Overwatch", "mp_morningwood" to "Black Box",
        "mp_meteora" to "Sanctuary", "mp_cement" to "Foundation", "mp_qadeem" to "Oasis", "mp_terminal_cls" to "Terminal",
        "mp_shipbreaker" to "Decommission", "mp_roughneck" to "Offshore", "mp_moab" to "Gulch", "mp_boardwalk" to "Boardwalk",
        "mp_nola" to "Parish",
    )

    /** And its packs' Special Ops missions: a Collection holds several, so its package's name is none of theirs. */
    private val missionNames = mapOf(
        "so_escape_rescue_2_so" to "Black Ice", "so_infiltrate_intro" to "Negotiator", "so_coop_vlad_ep01" to "Kill Switch",
        "so_escape_hamburg" to "Iron Clad", "so_demolition_slava_hunt" to "Arctic Recon",
        "so_rooftop_dubai_specops" to "Vertigo", "so_spotlight_castle" to "Light 'Em Up",
        "so_support_dam_specops" to "Special Delivery",
    )

    /** World at War's three Nazi Zombies levels that came in its map packs; the disc's own is Nacht der Untoten. */
    private val zombiesNames = mapOf(
        "nazi_zombie_asylum" to "Verrückt", "nazi_zombie_sumpf" to "Shi No Numa", "nazi_zombie_factory" to "Der Riese",
    )

    /**
     * The levels in the dlc folder's packages that the disc's menus do not
     * list: Modern Warfare 3's Special Ops, World at War's Nazi Zombies.
     */
    fun levels(context: Context): List<Level> = when {
        Title.isMw3 -> specialOps(packageFiles(context))
        Title.isWaw -> zombies(packageFiles(context))
        else -> emptyList()
    }

    private fun packageFiles(context: Context): List<String> = installed(context).flatMap {
        try {
            rootFiles(it.file)
        } catch (_: IOException) {
            emptyList()
        }
    }

    /**
     * Each so_<level>.ff at a package's root, once (a Collection and a
     * single drop may both hold it). A Survival map is named after its
     * map; a level neither table knows, by its file.
     */
    internal fun specialOps(files: List<String>): List<Level> = zones(files).filter { it.startsWith("so_") }.map { level ->
        val map = level.removePrefix("so_survival_")
        Level(level, if (map != level) "Survival: " + (mapNames[map] ?: map) else "Mission: " + (missionNames[level] ?: level))
    }.sortedBy { it.name }

    /**
     * The packs' Nazi Zombies levels, in the order they came out. Only the
     * three by name: a level's zone has others beside it that begin as it
     * does (nazi_zombie_prototype_load.ff on the disc) and are no level.
     */
    internal fun zombies(files: List<String>): List<Level> {
        val zones = zones(files).toSet()
        return zombiesNames.filterKeys { it in zones }.map { (level, name) -> Level(level, name) }
    }

    private fun zones(files: List<String>): List<String> =
        files.map { it.lowercase() }.filter { it.endsWith(".ff") }.map { it.removeSuffix(".ff") }.distinct()

    /**
     * The names of the files at a package's root. The file table is a chain
     * of 4 KB blocks of 64-byte entries (the name, its length in the low six
     * bits of the byte at 0x28, the folder it is in at 0x32); a block's
     * place in the file and the block after it are as tools/stfs.py has
     * them, for the read-only layout a downloaded package has.
     */
    private fun rootFiles(file: File): List<String> {
        val names = ArrayList<String>()
        java.io.RandomAccessFile(file, "r").use { input ->
            fun offset(block: Int): Long {
                var tables = 0
                if (block >= 0xAA) tables += block / 0xAA + 1
                if (block >= 0x70E4) tables += block / 0x70E4 + 1
                return 0xC000L + (block + tables).toLong() * 0x1000
            }
            val head = ByteArray(5)
            input.seek(0x37C)
            input.readFully(head)
            fun byte(bytes: ByteArray, at: Int) = bytes[at].toInt() and 0xFF
            val blocks = byte(head, 0) or (byte(head, 1) shl 8)
            var block = byte(head, 2) or (byte(head, 3) shl 8) or (byte(head, 4) shl 16)
            val table = ByteArray(0x1000)
            val next = ByteArray(3)
            for (i in 0 until blocks) {
                input.seek(offset(block))
                input.readFully(table)
                for (entry in 0 until 0x1000 step 0x40) {
                    val flags = byte(table, entry + 0x28)
                    val length = flags and 0x3F
                    if (length == 0) return names
                    val atRoot = byte(table, entry + 0x32) == 0xFF && byte(table, entry + 0x33) == 0xFF
                    if (atRoot && flags and 0x80 == 0) names.add(String(table, entry, length, Charsets.ISO_8859_1))
                }
                input.seek(offset(block - block % 0xAA) - 0x1000 + (block % 0xAA) * 0x18 + 0x15)
                input.readFully(next)
                block = (byte(next, 0) shl 16) or (byte(next, 1) shl 8) or byte(next, 2)
            }
        }
        return names
    }
}

/**
 * The game as the player's title update makes it.
 *
 * Advanced Warfare's multiplayer: another executable than the disc's, so
 * another library of the app and another of the game code (awmp17;
 * docs/dlc.md). The map packs and Exo Zombies are for it, and it plays only
 * with others who have it, as an updated console does. It is what the
 * multiplayer starts as while the update's package and every Compatibility
 * Pack are in the dlc folder and its game code is on the device; otherwise
 * the disc's.
 *
 * Call of Duty 4's multiplayer likewise (docs/title-updates.md): title
 * update 4 makes another executable of it and leaves the campaign's as the
 * disc has it, so there is one library of the update (cod4mptu4) and the
 * campaign is the disc's with or without the package. The update is the
 * player's choice and asks for no Compatibility Pack; it plays only with
 * others who have it, and the disc's multiplayer is what starts without it.
 *
 * A game whose update makes both of its executables another has two
 * libraries ([LIBRARY_SP] and [LIBRARY]), both built from the disc and the
 * update's package, and both started in place of the disc's while the
 * package is in the dlc folder and both are here: one game, one version of
 * it, as the profile the two executables share is. Without the package the
 * game is the disc's, which stays a way to play it.
 *
 * Black Ops III is nothing else ([required]): the disc alone has neither a
 * multiplayer map nor the zombies' (docs/BO3-BRINGUP.md), so both of its
 * titles are the update's, built from the disc and the update's package, and
 * there is no game until that package and Compatibility Packs 1 and 2 are here.
 */
object TitleUpdate {
    /** The library's name, "" in an app whose game has no such build. */
    const val LIBRARY: String = BuildConfig.LIBRARY_MP_UPDATE

    /** The campaign's library as the update makes it: "" where the update does not change that executable. */
    const val LIBRARY_SP: String = BuildConfig.LIBRARY_SP_UPDATE

    /** Every library of the update this app has, to be built or found before the update is used. */
    val libraries: List<String> = listOf(LIBRARY_SP, LIBRARY).filter { it.isNotEmpty() }

    /**
     * Exo Zombies is the updated multiplayer in another mode, which the
     * updated campaign's menu names in the launch data it starts it with:
     * 0x3F8 bytes, the first word 11 and the mode, 5, at 0x3D8
     * (docs/AW-BRINGUP.md). The campaign here is the disc's and has no such
     * entry, so the launcher has it.
     */
    val zombiesLaunchData: String = "0000000b" + "00".repeat(0x3D4) + "00000005" + "00".repeat(0x1C)

    /** Whether the game is played only as its update makes it. */
    val required: Boolean = Title.isBo3

    /** Whether the update's package, every Compatibility Pack it asks for and its game code are all here. */
    @Volatile
    var ready: Boolean = false
        private set

    /** Whether the multiplayer is the update's in this process's runs, where the disc's is the other choice. */
    val inUse: Boolean
        get() = LIBRARY.isNotEmpty() && ready

    /** Whether a game that is [required] to have its update has not got the package yet. */
    @Volatile
    var updateMissing: Boolean = false
        private set

    /** Whether the update's package is there and its game code is missing: the app builds it then. */
    @Volatile
    var codeMissing: Boolean = false
        private set

    /**
     * The Compatibility Packs still to add (Dlc.missingCompatibilityPacks),
     * counted while the update's package is there or the game is nothing
     * without it: the multiplayer stays the disc's until there are none, or
     * the game does not start, and the launcher and Add DLC say which.
     */
    @Volatile
    var missingPacks: List<Int> = emptyList()
        private set

    /** Looks again: as each process starts, and when the player adds or removes a package. */
    fun refresh(context: Context) {
        if (LIBRARY.isEmpty() && !required) return
        val packages = Dlc.installed(context)
        val update = packages.any { it.header.update }
        val code = if (required) Title.carried.all { GameLibrary.current(context, it.library) } else GameLibrary.updateReady(context)
        missingPacks = if (update || required) Dlc.missingCompatibilityPacks(packages) else emptyList()
        ready = update && code && missingPacks.isEmpty()
        updateMissing = required && !update
        codeMissing = update && !code
    }
}
