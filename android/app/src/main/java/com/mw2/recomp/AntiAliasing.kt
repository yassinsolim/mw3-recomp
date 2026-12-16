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

    /** Whether the stop draws the title's multisampled surfaces with more than one sample. */
    fun multisampled(mode: Int): Boolean = mode == TWO || mode == FOUR

    /**
     * The runtime's switches for the stop (docs/switches.md), as name to
     * value pairs, every one of them each time: an empty value is the switch
     * unset, and is still written, since the runtime's own default for a
     * phone is `MW2_NO_MSAA=1` wherever nothing was.
     */
    fun switches(mode: Int): List<Pair<String, String>> = listOf(
        "MW2_NO_MSAA" to if (multisampled(mode)) "" else "1",
        "MW2_MSAA" to if (mode == FOUR) "4" else "",
        "MW2_FXAA" to if (mode == FXAA) "1" else "",
    )

    /** The stop as the log's graphics line names it. */
    fun logName(mode: Int): String = when (mode) {
        FXAA -> "FXAA"
        TWO -> "the title's multisampling"
        FOUR -> "4x multisampling"
        else -> "off"
    }
}
