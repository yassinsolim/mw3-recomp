package com.mw2.recomp

import android.content.Context
import androidx.annotation.StringRes
import java.text.NumberFormat
import java.util.Locale

/**
 * Which title update each game's setup needs, and what is said of a
 * package that is another one.
 *
 * A player whose title update was the wrong one was told "This title update
 * does not apply to this disc's default.xex", with the disc's SHA-256 equal
 * to the supported disc's (Discord C0116, C0119): the disc was never the
 * trouble. A package says which update it is in its own header, the version
 * the console wrote at 0x358 (PackageCheck.Header.version), so the setup
 * reads that before anything is patched and says plainly which update it
 * found, which the app needs and what that file is called on the console.
 *
 * Black Ops III's header cannot do that: every one of its updates is the
 * file `tu00000005_00000000` and says version 5 and base version 5 (the disc's
 * version), so the number in the name and in the header is the same for all
 * of them. The sites that list the updates number them by release (Title
 * Update 2 to 8), and the app's game code is built for the newest alone (the
 * executables it makes, install.cpp). A player who took "title update 5" from
 * the app's own wording to such a list got an older update whose patch does not
 * apply to the disc's executable (Discord C0520 and seven more, the hub issues
 * #217 #336 #375 #471 #490 #510). So the setup names that update by its size,
 * exactly, and knows the sizes of the older ones it has seen.
 *
 * Call of Duty 4's header says version 1, the disc's, and so nothing of the
 * update either; the name the console shows for its package ends in the
 * update's number ("... Title Update #4"), so that is read instead.
 *
 * So does World at War's, whose header says version 8, the disc's, and whose
 * name ends in "Title Update #7".
 *
 * Four games play an update's executables (Dlc.takesUpdate): Advanced
 * Warfare (title update 17), Black Ops III (the newest of its updates) and,
 * where the player adds it, Call of Duty 4's multiplayer (title update 4)
 * and World at War (title update 7). Modern Warfare 2 and 3, Black Ops and
 * Ghosts play the disc as it is and need none; Modern Warfare 2's title
 * update 6 apps download theirs. A package of those four is "needed by no
 * game here".
 */
object UpdateNeeds {
    /**
     * A title update of a game that is in circulation and is not the one the
     * app needs, told by the number of blocks its package says it has (the
     * header's word at 0x395), which with the layout of a read-only package
     * is its length: [bytes]. [label] is the number the sites that list the
     * updates give it, and has nothing to do with the number in the file's
     * name.
     */
    class Older(val label: Int, val bytes: Long, val blocks: Int)

    /**
     * The update a game's app is built for: its [number] as the players and
     * the console call it, the [files] the console names its package by (in
     * Content\0000000000000000\<title>\000B0000), and whether the package's
     * own version field IS that number ([versionIsNumber]: seen in Black Ops
     * III's, which says 5 in the header of all its updates). Advanced
     * Warfare's two pressings each have a package named by the disc's
     * version, and what their header's version says has not been read from a
     * package of the other number, so a package of that game is never refused
     * by it.
     *
     * [numberInName] is for a game whose packages say the update's number
     * in the name the console shows and not in the version field (Call of
     * Duty 4's: "Call of Duty 4 Modern Warfare Title Update #4").
     *
     * [bytes] and [blocks] are the length and the block count of the one
     * package the app can build from, 0 for a game whose packages are not
     * told by their size; [older] are the other updates of the game that
     * players have brought and that cannot be built from.
     */
    class Need(
        val number: Int, val files: String, val versionIsNumber: Boolean,
        val bytes: Long = 0, val blocks: Int = 0, val older: List<Older> = emptyList(),
        val numberInName: Boolean = false,
    )

    // Black Ops III's updates as the sites that list them number them: 2 to 6 and 8 were read (the sizes and block
    // counts are the packages' own, measured on 14 December 2026); 8 is the newest and the only one the app builds
    // from, whose SHA-256 is de5c4c1f91cc6b3f23fd564038662b667cec4aee0a8cc4615e9e0b1cfbb29bc4 (UpdateNeedsTest).
    private val BLACK_OPS_III = Need(
        5, "tu00000005_00000000", versionIsNumber = true, bytes = 116_740_096L, blocks = 28_322,
        older = listOf(
            Older(2, 54_083_584L, 13_114),
            Older(3, 59_355_136L, 14_394),
            Older(4, 105_443_328L, 25_580),
            Older(5, 123_998_208L, 30_082),
            Older(6, 123_985_920L, 30_079),
        ),
    )
    private val ADVANCED_WARFARE = Need(17, "tu00000010_00000000 / tu00000015_00000000", versionIsNumber = false)
    // Call of Duty 4 plays the disc's executables or, with this package, the multiplayer as title update 4 makes it
    // (docs/title-updates.md); the campaign is the disc's either way. The package that was read (STFS "LIVE", type
    // 000B0000, title 415607E6, media id 15E8CF88, 338 blocks, 1,441,792 bytes, SHA-256
    // 43c7e3e165acbcfe6ecf898df42a22c786de99091f8b580f1f2e9bd39424fd37) says version 1 and base version 1 in its
    // header: the disc's version, which says nothing of the update. Its name does, "Call of Duty 4 Modern Warfare
    // Title Update #4", so a package whose name ends in another number is refused by it, and one whose name has no
    // number is left to the patch (the image's SHA-256, runtime/install/install.cpp). The package was read under the
    // name it is downloaded by, TU_10LC1V6_0000004000000.0000000000101; what a console's hard disk calls it was not
    // seen, so no such name is told here.
    private val CALL_OF_DUTY_4 = Need(
        4, "TU_10LC1V6_0000004000000.0000000000101", versionIsNumber = false, numberInName = true,
    )
    // World at War plays the disc's executables or, with this package, both as title update 7 makes them
    // (docs/title-updates.md). The package that was read (STFS "LIVE", type 000B0000, title 4156081C, 885 blocks,
    // 3,698,688 bytes, SHA-256 72cc828ce20141f6616c5c0c2766ca7ee21d0bd64edf0746d58a22e21f392597) says version 8 and
    // base version 8 in its header, the disc's, and is called "Call of Duty: World at War Title Update #7". It was
    // read under the name it is downloaded by; what a console's hard disk calls it was not seen.
    private val WORLD_AT_WAR = Need(
        7, "TU_10LC20S_0000010000000.00000000001O8", versionIsNumber = false, numberInName = true,
    )
    // Black Ops II plays the disc's executables or, with this package, the update's (docs/BO2-BRINGUP.md). The
    // package of title update 18 (STFS, type 000B0000, title 415608C3, media id 05C7492A) is called
    // tu00000002_00000000 and says version 2 and base version 2 in its header: the disc's version, which says
    // nothing of the update, so the patch decides (its executables' SHA-256, runtime/install/install.cpp).
    private val BLACK_OPS_II = Need(18, "tu00000002_00000000", versionIsNumber = false)

    /** The update the game with this title number needs; null for a game that plays its disc as it is. */
    fun need(titleId: Long): Need? = when (titleId) {
        0x4156091DL -> BLACK_OPS_III
        0x41560914L -> ADVANCED_WARFARE
        0x415607E6L -> CALL_OF_DUTY_4
        0x4156081CL -> WORLD_AT_WAR
        0x415608C3L -> BLACK_OPS_II
        else -> null
    }

    /**
     * The launcher's version line [line], which names the disc's version,
     * with the title update the multiplayer of the game [titleId] is played
     * as while that update is [inUse]: "... · DISC VERSION · MULTIPLAYER:
     * TITLE UPDATE 4". [line] as it is for a game with no update, while the
     * update is not in use, and for an empty line.
     */
    fun versionLine(line: String, titleId: Long, inUse: Boolean): String {
        val need = need(titleId)
        return if (inUse && need != null && line.isNotEmpty()) "$line · MULTIPLAYER: TITLE UPDATE ${need.number}" else line
    }

    /** The known older update of the game [titleId] that a package of [blocks] blocks is; null when it is none. */
    fun older(titleId: Long, blocks: Int): Older? = need(titleId)?.older?.firstOrNull { it.blocks == blocks }

    /** What a title update package is to a game. */
    sealed class Verdict {
        /** The one the game needs. */
        object Fits : Verdict()

        /** [found] is not the number the game needs. */
        class Wrong(val found: Int, val need: Need) : Verdict()

        /** The game needs this update, but its header cannot tell whether this is it: the patch itself says. */
        class Unverified(val need: Need) : Verdict()

        /** The game needs no title update. */
        object NotNeeded : Verdict()
    }

    private val numberAtEnd = Regex("""#(\d{1,3})$""")

    /** The update's number a package's [name] ends in ("... Title Update #4"); null for a name that ends in none. */
    fun numberInName(name: String): Int? = numberAtEnd.find(name.trim())?.groupValues?.get(1)?.toIntOrNull()

    /**
     * What the package of title update [version], which the console shows
     * as [name], is to the game [titleId]. The number is the version where
     * the game's packages say it there, the one its name ends in where they
     * say it there; a package that says it in neither place is the patch's
     * to judge.
     */
    fun verdict(titleId: Long, version: Int, name: String = ""): Verdict {
        val need = need(titleId) ?: return Verdict.NotNeeded
        val found = when {
            need.versionIsNumber -> version
            need.numberInName -> numberInName(name)
            else -> null
        } ?: return Verdict.Unverified(need)
        return if (found == need.number) Verdict.Fits else Verdict.Wrong(found, need)
    }

    /**
     * A string of the app and what it is formatted with, as for a disc's
     * refusal (DiscRefusalMessage). A [Long] among the [args] is a length in
     * bytes and is shown with the language's digit grouping, a [List] is
     * shown as its items with commas ([text]).
     */
    class Message(@StringRes val id: Int, val args: List<Any>)

    /**
     * The sentence for a package called [name] that is not what game [titleId]
     * needs: the update's number it is and the one needed, or that the game
     * needs none. Null for a package the game takes.
     */
    fun message(titleId: Long, name: String, version: Int): Message? = when (val verdict = verdict(titleId, version, name)) {
        is Verdict.Wrong -> Message(R.string.dlc_check_wrong_update, listOf(name, verdict.found, verdict.need.number, verdict.need.files))
        Verdict.NotNeeded -> Message(R.string.dlc_check_unneeded_update, listOf(name))
        is Verdict.Fits, is Verdict.Unverified -> null
    }

    /**
     * The sentence for a package called [name], of [blocks] blocks, that is a
     * known older update of the game [titleId]: how long it is and the
     * number the sites give it, then the file the app needs, by its name and
     * its exact length. Null for a package that is no known older update.
     */
    fun olderMessage(titleId: Long, name: String, blocks: Int): Message? {
        val need = need(titleId) ?: return null
        val older = need.older.firstOrNull { it.blocks == blocks } ?: return null
        return Message(R.string.dlc_check_older_update, listOf(name, older.bytes, older.label, need.files, need.bytes))
    }

    /**
     * What goes after the failure of a title update that was taken (a package
     * of the right number, or one whose number cannot be told) and still
     * did not make this game's executable. For a game whose one update is
     * known by its length (Black Ops III), which file the app needs and how
     * long the [added] packages were, which a player can compare: every
     * update of that game has the same name, and a package that stopped part-way
     * is refused when it is added, so this one is another update. For the
     * others, which update the app needs, and that a copy cut short or
     * damaged looks the same. Null for a game with no update.
     */
    fun hint(titleId: Long, added: List<Long> = emptyList()): Message? {
        val need = need(titleId) ?: return null
        if (need.bytes > 0 && added.isNotEmpty()) return Message(R.string.build_update_hint_exact, listOf(need.files, need.bytes, added))
        return Message(R.string.build_update_hint, listOf(need.number, need.files))
    }

    /**
     * [refusal], the patcher's own words, and below it [hint] in the app's
     * language when the game has an update: [added] are the lengths of the
     * packages that were tried.
     */
    fun explain(context: Context, titleId: Long, refusal: String, added: List<Long> = emptyList()): String =
        hint(titleId, added)?.let { "$refusal\n\n${text(context, it)}" } ?: refusal

    fun text(context: Context, message: Message): String =
        context.getString(message.id, *message.args.map { shown(it) }.toTypedArray())

    /** An argument as the sentence shows it: a length with the digit grouping of [locale], a list as its items. */
    fun shown(argument: Any, locale: Locale = Locale.getDefault()): Any = when (argument) {
        is Long -> NumberFormat.getIntegerInstance(locale).format(argument)
        is List<*> -> argument.joinToString(", ") { shown(it ?: "", locale).toString() }
        else -> argument
    }
}
