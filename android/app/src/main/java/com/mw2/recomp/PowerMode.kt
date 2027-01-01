package com.mw2.recomp

/**
 * How much of the battery a run may use (Settings, Graphics, Power mode).
 *
 * It bounds what the other graphics settings ask for and changes none of
 * them: a preset or the player's own frame-rate limit and resolution stay as
 * they were set, and are the run's again in another mode. What it does goes to
 * the runtime through the runtime's own switches (docs/switches.md), so each
 * part can be tried alone.
 *
 * - [BALANCED], the default: a frame-rate limit left on Auto starts at 60 and
 *   not at the screen's fastest. A limit the player chose is kept.
 * - [QUIET_60]: holds at most 60 frames a second even when a faster limit was
 *   chosen, caps the 3D scene to [SAVER_SCENE] percent of its width while
 *   keeping the HUD and menus sharp, and caps menus to [MENU_LIMIT] — for
 *   cool, quiet 60 FPS handheld play without dropping to 30/40 FPS.
 * - [SAVER]: no limit goes over [saverLimit], and the 3D scene is drawn at
 *   [SAVER_SCENE] percent of its width at most. The HUD and the menus are
 *   drawn at the frame's size and stay sharp.
 * - [PERFORMANCE]: nothing is bounded, menus included.
 *
 * No Android in it, so the rules are checked without a phone (PowerModeTest).
 */
object PowerMode {
    const val BALANCED = 0
    const val SAVER = 1
    const val PERFORMANCE = 2
    const val QUIET_60 = 3

    /** Where Auto starts at most in [BALANCED]. */
    const val BALANCED_LIMIT = 60

    /** The most of its width the 3D scene is drawn at in [SAVER]; the runtime takes its step at or above it (76%). */
    const val SAVER_SCENE = 75

    /** The frames a second a menu is drawn at (MW2_MENU_FPS, runtime/menu_rate.h). */
    const val MENU_LIMIT = 30

    /**
     * The most frames a second [SAVER] draws: 40 on a screen with a mode that
     * shows them evenly (three blanks each at 120 Hz), 45 on one that has 90
     * Hz and no such mode, and 30 on a 60 Hz screen, where 40 would be on it
     * for one blank and two in turn.
     */
    fun saverLimit(modes: List<Float>): Int =
        listOf(40, 45).firstOrNull { limit -> modes.any { shows(it, limit) } } ?: SAVER_SLOWEST

    /** What [SAVER] falls to where nothing faster is shown evenly. */
    private const val SAVER_SLOWEST = 30

    /**
     * Whether a run in [SAVER] is to fall from [limit] to [SAVER_SLOWEST] on
     * a screen that is at [hz]: having a mode is not being given it. An AYN
     * Thor has 120 Hz, and its own settings can hold it at 60.
     */
    fun uneven(mode: Int, limit: Int, hz: Float): Boolean =
        mode == SAVER && limit > SAVER_SLOWEST && !shows(hz, limit)

    /** Whether a mode shows every frame of [limit] a second for the same number of blanks; a panel's own rate is off by up to 2%. */
    private fun shows(mode: Float, limit: Int): Boolean {
        val blanks = Math.round(mode / limit)
        return blanks >= 1 && kotlin.math.abs(mode / (limit * blanks) - 1) < 0.02f
    }

    /** The limit a run is given where the player chose [chosen]. */
    fun limit(mode: Int, chosen: Int, modes: List<Float>): Int = when (mode) {
        SAVER -> minOf(chosen, saverLimit(modes))
        QUIET_60 -> minOf(chosen, BALANCED_LIMIT)
        else -> chosen
    }

    /**
     * The rates a run that follows the device may be held to, of the
     * [steps] the screen gives it (FrameRates.steps), fastest first and
     * never none.
     */
    fun steps(mode: Int, steps: List<Int>, modes: List<Float>): List<Int> = when (mode) {
        PERFORMANCE -> steps
        SAVER -> {
            val most = saverLimit(modes)
            (listOf(most) + steps.filter { it < most }).distinct()
        }
        else -> steps.filter { it <= BALANCED_LIMIT }.ifEmpty { listOf(minOf(steps.first(), BALANCED_LIMIT)) }
    }

    /**
     * The scene's switches (ResolutionScale.sceneOptions) under the mode:
     * in [SAVER] and [QUIET_60] a scene that follows the load starts at
     * [SAVER_SCENE], and one of a fixed size is no larger.
     */
    fun sceneOptions(mode: Int, options: List<Pair<String, String>>): List<Pair<String, String>> {
        if (mode != SAVER && mode != QUIET_60) return options
        val given = options.toMap()
        fun atMost(name: String) = minOf(given[name]?.toIntOrNull() ?: SAVER_SCENE, SAVER_SCENE).toString()
        return when {
            "MW2_SCENE_SHARE" in given -> options.map { if (it.first == "MW2_SCENE_SHARE") it.first to atMost(it.first) else it }
            // Whole whatever the load: a fixed share in place of the stepping that is off.
            given["MW2_SCENE_DYNAMIC"] == "0" ->
                options.filter { it.first != "MW2_SCENE_DYNAMIC" } + ("MW2_SCENE_SHARE" to SAVER_SCENE.toString())
            else -> options.filter { it.first != "MW2_SCENE_CEILING" } + ("MW2_SCENE_CEILING" to atMost("MW2_SCENE_CEILING"))
        }
    }

    /** MW2_MENU_FPS, or 0 for none. */
    fun menuLimit(mode: Int): Int = if (mode == PERFORMANCE) 0 else MENU_LIMIT

    /** The mode in English, for the log and the reports. */
    fun name(mode: Int): String = when (mode) {
        SAVER -> "battery saver"
        PERFORMANCE -> "performance"
        QUIET_60 -> "quiet 60"
        else -> "balanced"
    }
}

/**
 * The Battery saver's step down when the phone is hot: 30 frames a second from
 * Android's "moderate" on (PowerManager.currentThermalStatus), the first state
 * in which the system itself starts to slow a game, unevenly. It is let go in
 * "light" or cooler, and not within [HOLD_MS]: the cooler state is what the
 * step brings, and going back at once would bring the heat back.
 */
class HeatStep(private val mode: Int) {
    private var since = 0L

    var on = false
        private set

    /** The state now; whether [on] has changed by it. */
    fun changed(status: Int, nowMs: Long): Boolean {
        if (mode != PowerMode.SAVER) return false
        val hot = status >= MODERATE
        if (hot == on || (on && nowMs - since < HOLD_MS)) return false
        on = hot
        since = nowMs
        return true
    }

    companion object {
        const val MODERATE = 2
        const val LIMIT = 30
        const val HOLD_MS = 120_000L
    }
}
