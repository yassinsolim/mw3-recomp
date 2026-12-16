package com.mw2.recomp

/**
 * The Anti-aliasing setting (Settings, Graphics, and the game's menu): what
 * smooths the picture's edges, of the ways the runtime has
 * (docs/rendering.md, Multisampling and Edges smoothed on the way to the
 * window).
 *
 * - [OFF], the default on every phone: the title's 2x and 4x surfaces are
 *   drawn at one sample (`MW2_NO_MSAA=1`).
 * - [FXAA]: still one sample, and the finished frame is filtered on its way
 *   to the window (`MW2_FXAA=1`), one pass over the frame.
 * - [TWO]: multisampling at the title's own counts, which is 2x for the
 *   scene in every title, the console's. It is what the switch this choice
 *   replaces ("Smooth edges (multisampling)") turned on. A count the
 *   graphics chip lacks is drawn at the next it has, so a chip with no 2x
 *   draws 4x: a Mali-G57 offers 4x and 8x only.
 * - [FOUR]: every surface the title multisamples at 4x (`MW2_MSAA=4`).
 *
 * What is shown is what the phone's chip draws ([offered], [label]): the
 * game's renderer reports the counts it has (Prefs.sampleCounts), a
 * multisampled stop is named by the count it is drawn at, and two stops that
 * would draw the same are one. The Mali-G57 is offered Off, FXAA and 4x.
 * Until a game has run on the install the counts are not known, and only Off
 * and FXAA are offered, with the multisampled stop in force if there is one.
 * A title whose picture is not whole with multisampling on every chip has the
 * multisampled stops only where it was seen whole (Title.multisamplingAdrenoOnly,
 * [multisampling], [counts], [inTitle]): World at War has them on a Qualcomm
 * Adreno, named by the OpenGL ES driver, and is offered Off and FXAA on an ARM
 * Mali and on any other chip, where a 2x or 4x stored for it draws as Off.
 *
 * Multisampling is heavy on a tiled chip, which stores every sample of the
 * scene and resolves it afterwards: Modern Warfare 2 on a Mali-G57 MC1 drew
 * 9.5 frames a second at one sample and 6.0 at four, the scene at its whole
 * size (2026-12-15, a Skyth K56 with its clock held at 384 MHz). Hence the
 * default, and the filter as the cheap way.
 *
 * Nothing Android in the rules, so they are checked without a phone
 * (AntiAliasingTest).
 */
object AntiAliasing {
    const val OFF = 0
    const val FXAA = 1
    const val TWO = 2
    const val FOUR = 3

    /** The setting's stops in the order they are shown: the index is the value stored. */
    val STOPS = listOf(OFF, FXAA, TWO, FOUR)

    /**
     * The stop in force. [stored] is what this setting wrote, null where it
     * never did; [oldSwitch] is the on/off switch apps before it kept, null
     * where that was never written either. A player who had the switch on
     * keeps what it gave him, the title's own multisampling; anything else,
     * and a value that is no stop, is off.
     */
    fun mode(stored: Int?, oldSwitch: Boolean?): Int =
        stored?.let { if (it in STOPS) it else OFF } ?: if (oldSwitch == true) TWO else OFF

    /**
     * Whether a title has the multisampled stops on this phone's chip. [adrenoOnly] is
     * Title.multisamplingAdrenoOnly: the title came out black with multisampling on a Mali-G57 and was seen
     * whole on an Adreno 650, so it has the stops on a Qualcomm Adreno and on no other chip, nor on one that
     * does not name itself. Every other title has them on every chip. [gpuText] is what DeviceInfo.gpu says
     * (the OpenGL ES driver's strings), asked only for a title that needs the chip, so it is known on the
     * first start, before any game has run.
     */
    fun multisampling(adrenoOnly: Boolean, gpuText: () -> String): Boolean =
        !adrenoOnly || Gpu.parse(gpuText()).vendor == Gpu.ADRENO

    /**
     * [mode] as a title draws it: a multisampled stop is off where the title
     * has no multisampling ([multisampling] false, [multisampling] of the
     * title and the chip), whatever left it there: the old switch, settings
     * restored from another build of the app, a stop chosen on a chip that
     * had it.
     */
    fun inTitle(mode: Int, multisampling: Boolean): Int =
        if (multisampling || !multisampled(mode)) mode else OFF

    /**
     * The counts a title's stops are offered by ([offered], [place],
     * [label]): the chip's ([chip], 0 while not known), or one sample alone
     * for a title with no multisampling, which is offered what a chip that
     * cannot multisample is, Off and FXAA, before a game has run and after.
     */
    fun counts(chip: Int, multisampling: Boolean): Int = if (multisampling) chip else 1

    /** Whether the stop draws the title's multisampled surfaces with more than one sample. */
    fun multisampled(mode: Int): Boolean = mode == TWO || mode == FOUR

    /**
     * The runtime's switches for the stop (docs/switches.md), as name to
     * value pairs, every one of them each time: an empty value is the switch
     * unset, and is still written, since the runtime's own default for a
     * phone is `MW2_NO_MSAA=1` wherever nothing was. A null value is the
     * switch taken out of the environment: `MW2_MSAA` at every stop but
     * [FOUR], in a title that has multisampling on this chip ([multisampling],
     * which Prefs.multisampling applies), as the app before this setting left it, so
     * that a count the player wrote in the title's `.env` (`files/.env`, or `files/mp/.env`
     * for the multiplayer)
     * still stands (settings.cpp skips a name that is set). It stands at
     * Off and FXAA too: the runtime reads a count of two or more over
     * `MW2_NO_MSAA=1` (msaa_choice.h), which is how a player gets
     * multisampling from a setting that has no stop for his count. In a
     * title with none, `MW2_MSAA` is written empty, which hides the
     * `.env`'s line, so that no count there draws a picture the title does
     * not have whole.
     */
    fun switches(mode: Int, multisampling: Boolean): List<Pair<String, String?>> = listOf(
        "MW2_NO_MSAA" to if (multisampled(mode)) "" else "1",
        "MW2_MSAA" to if (mode == FOUR) "4" else if (multisampling) null else "",
        "MW2_FXAA" to if (mode == FXAA) "1" else "",
    )

    /**
     * The sample count the scene is drawn at for the stop on a chip whose
     * counts are [counts] (Vulkan's sample count bits, bit n set: n samples;
     * NativeBridge.nativeSampleCounts), by the runtime's own rule
     * (HostSamples, renderer_targets.cpp): the title's 2x at the lowest
     * count the chip has from two up, and [FOUR] at the highest it has up to
     * four, or as [TWO] where it has neither. 1 where the stop does not
     * multisample or the chip cannot.
     */
    fun drawn(mode: Int, counts: Int): Int {
        if (!multisampled(mode)) return 1
        if (mode == FOUR) for (count in intArrayOf(4, 2)) if (counts and count != 0) return count
        var count = 2
        while (count <= 64) {
            if (counts and count != 0) return count
            count *= 2
        }
        return 1
    }

    /**
     * The stops to offer on a chip whose counts are [counts], in the order
     * shown. A multisampled stop is offered only where the chip draws it with
     * more than one sample, and [FOUR] only where that is another count than
     * [TWO]'s: a chip with 4x and 8x draws both at 4x and is offered one of
     * them. 0 is a chip not asked yet (no game has run on this install): what
     * it draws is not known, so no multisampled stop is offered but the one
     * in force, [mode], which a player who had the old switch on, or whose
     * settings were restored, must still see and be able to leave. All four
     * there offered a Mali-G57 a 2x it does not have.
     */
    fun offered(counts: Int, mode: Int): List<Int> = STOPS.filter { stop ->
        !multisampled(stop) || if (counts == 0) stop == mode else
            drawn(stop, counts) > 1 && (stop == TWO || drawn(stop, counts) != drawn(TWO, counts))
    }

    /**
     * The place in [offered] of the stop the stored [mode] draws as: its own
     * where it is offered, else that of the offered stop drawn at the same
     * count, else off's, the chip having no multisampling.
     */
    fun place(mode: Int, counts: Int): Int {
        val stops = offered(counts, mode)
        val own = stops.indexOf(mode)
        if (own >= 0) return own
        return stops.indexOfFirst { multisampled(it) && drawn(it, counts) == drawn(mode, counts) }.coerceAtLeast(0)
    }

    /**
     * What the stop is called on a chip whose counts are [counts]: one of
     * [names], the language's four ("Off", "FXAA", "2x", "4x"), except that a
     * multisampled stop is named by the count the chip draws it at once that
     * is known.
     */
    fun label(stop: Int, counts: Int, names: List<String>): String =
        if (counts != 0 && multisampled(stop)) "${drawn(stop, counts)}x" else names[stop]

    /** The stop as the log's graphics line names it. */
    fun logName(mode: Int): String = when (mode) {
        FXAA -> "FXAA"
        TWO -> "the title's multisampling"
        FOUR -> "4x multisampling"
        else -> "off"
    }
}
