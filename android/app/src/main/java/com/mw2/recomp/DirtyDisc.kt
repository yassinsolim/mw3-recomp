package com.mw2.recomp

import android.content.Context
import java.text.NumberFormat

/**
 * The game's own disc read error, said when the player is back on the
 * launcher.
 *
 * A title that cannot read part of its disc calls XamShowDirtyDiscErrorUI
 * and quits; the runtime logs "the title reported a dirty disc"
 * (runtime/kernel/xam.cpp), the run's process ends by itself with exit code
 * 0, and the app closed without a word -- so players with a damaged,
 * incomplete or repacked image took it for the graphics driver. The newest
 * run in game.log is read when the launcher comes back, and a run that
 * reported one is told of once ([Prefs.dirtyDiscSeen], by its process).
 */
object DirtyDisc {

    /** The runtime's line (runtime/kernel/xam.cpp, XamShowDirtyDiscErrorUI). */
    const val LINE = "the title reported a dirty disc"

    private const val RUN_MARKER = "===== new run, pid "

    /** The process of [gameLog]'s newest run when that run reported a dirty disc; null when it did not, or there is none. */
    fun reportedBy(gameLog: String): Int? {
        val start = gameLog.lastIndexOf(RUN_MARKER)
        if (start < 0) return null
        val run = gameLog.substring(start)
        if (!run.contains(LINE)) return null
        return run.substring(RUN_MARKER.length).substringBefore(' ').toIntOrNull()
    }

    /** The run to tell the player of, or null: one already told of is not told again. Reads game.log, so not for the main thread. */
    fun pending(context: Context, prefs: Prefs): Int? =
        reportedBy(DriverRescue.gameLog(context))?.takeIf { it != prefs.dirtyDiscSeen }

    /**
     * An image the game is played from: what the player calls it, its size (below zero: unknown), its SHA-256's
     * verdict, and how many bytes the disc's files need past its end (0: none, or not known).
     */
    class Image(val label: String, val size: Long, val verdict: DiscHash.Verdict?, val missing: Long = 0L)

    /** Every image the game is played from, as the message names them. Opens them, so not for the main thread. */
    fun images(context: Context, prefs: Prefs): List<Image> =
        listOf(prefs.discImage to DiscImage.Kind.GAME, prefs.installDiscImage to DiscImage.Kind.INSTALL)
            .filter { it.first.isNotEmpty() }
            .map { (image, kind) ->
                val size = try {
                    DiscImage.open(context, image).use { it.size() }
                } catch (_: Throwable) {
                    -1L
                }
                Image(
                    DiscImage.label(context, image).substringAfterLast('/'), size,
                    if (size < 0) null else DiscHash.verdict(prefs, image, size),
                    if (size < 0) 0L else DiscCheck.check(context, image, kind)?.missing ?: 0L,
                )
            }

    /**
     * Whether the images the game is played from were all found to be the
     * supported disc byte for byte: the dirty disc is then not theirs.
     */
    fun imagesVerified(images: List<Image>): Boolean = images.isNotEmpty() && images.all { it.verdict == DiscHash.Verdict.SAME }

    /**
     * What the message says for the [images] the game is played from, paragraph by paragraph, each a list of the
     * app's sentences and what they are formatted with; [expected] is the supported disc's size, [number] writes a
     * number of bytes. An image cut short says by how much and what does that (a download or a copy that did not
     * finish): its size alone left the player to compare two long numbers (a copy cut at 68%). The sentence is the
     * setup's without its warning that the game will stop (`dirty_disc_cut`): here it has.
     */
    internal fun paragraphs(game: String, images: List<Image>, expected: Long?, number: (Long) -> String): List<List<DiscRefusalMessage>> {
        if (imagesVerified(images)) return listOf(listOf(DiscRefusalMessage(R.string.dirty_disc_message_same, listOf(game))))
        val first = mutableListOf(DiscRefusalMessage(R.string.dirty_disc_message, listOf(game)))
        if (expected != null) first += DiscRefusalMessage(R.string.dirty_disc_expected, listOf(number(expected)))
        val paragraphs = mutableListOf<List<DiscRefusalMessage>>(first)
        for (image in images) {
            if (image.size < 0) continue
            val said = mutableListOf(DiscRefusalMessage(R.string.dirty_disc_your_file, listOf(image.label, number(image.size))))
            if (image.verdict == DiscHash.Verdict.DIFFERS) said += DiscRefusalMessage(R.string.dirty_disc_differs, emptyList())
            if (image.missing > 0) said += DiscRefusalMessage(R.string.dirty_disc_cut, listOf(number(image.missing)))
            paragraphs += said
        }
        return paragraphs
    }

    /** What the message says, for the [images] the game is played from. */
    fun message(context: Context, images: List<Image>): String {
        val game = Setup.gameName(context) ?: context.getString(R.string.game_title)
        val numbers = NumberFormat.getIntegerInstance()
        return paragraphs(game, images, DiscCheck.disc()?.size) { numbers.format(it) }
            .joinToString("\n\n") { sentences -> sentences.joinToString(" ") { context.getString(it.id, *it.args.toTypedArray()) } }
    }
}
