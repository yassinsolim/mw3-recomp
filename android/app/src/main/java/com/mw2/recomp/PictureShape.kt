package com.mw2.recomp

import android.content.Context
import android.os.Build
import android.util.DisplayMetrics
import android.view.WindowManager
import kotlin.math.ceil
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt

/**
 * Settings, Graphics, Advanced, "Picture shape", as a run is given it
 * (docs/gameplay.md#picture-shape).
 *
 * 16:9 is the console's picture and the default. 4:3 is the game's own 4:3
 * mode: the runtime tells the title the TV is not widescreen
 * (MW2_PICTURE_43, runtime/render_size.cpp), so its menus and HUD are laid out
 * for 4:3 and its field of view is the 4:3 one, and shows the picture at 4:3
 * between black bars at the sides. Ultrawide is the screen's own shape where
 * the screen is wider than 16:9 and the title can be given a frame of another
 * shape (Title.hasUltrawide): the title draws a frame of that shape
 * (MW2_RENDER), so the view is wider and nothing is stretched. It is never
 * chosen for the player. The switches are read when the game starts.
 */
object PictureShape {
    const val NAME = "MW2_PICTURE_43"

    /** The frame the title draws, the picture's shape with it (runtime/render_size.cpp, render::Frame). */
    const val FRAME = "MW2_RENDER"

    /** The 3D scene under that frame (render::SceneAsked). */
    const val SCENE = "MW2_SCENE"

    /** The console's 16:9: the default. */
    const val WIDE = 0

    /** The 4:3 mode, pillarboxed. */
    const val FOUR_THREE = 1

    /** The screen's own shape, on a screen wider than 16:9, in a title that offers it. */
    const val ULTRAWIDE = 2

    // The Screen setting (Settings, Graphics; the in-game menu) as one control
    // over the two things it combines: the picture's shape and whether the
    // picture is fitted to the screen or stretched to fill it. mode = shape * 2
    // + fill for the two shapes that can be stretched, then one stop for
    // Ultrawide, which is the screen's shape and has nothing to stretch. So
    // each stop reads as the pair it is and nothing new is stored:
    // Prefs.screenMode is a view over pictureShape and fillScreen, which is what
    // the runtime (MW2_PICTURE_43, MW2_RENDER) and the surface sizing already read.

    /** 16:9, fitted to the screen between black bars as the shapes need. The default. */
    const val SCREEN_WIDE_FIT = 0

    /** 16:9, stretched to the edges of the screen. */
    const val SCREEN_WIDE_FILL = 1

    /** The game's own 4:3 mode, fitted to the screen between black bars at the sides. */
    const val SCREEN_4_3_FIT = 2

    /** The game's own 4:3 mode, stretched to the edges of the screen. */
    const val SCREEN_4_3_FILL = 3

    /** The screen's own shape: the last stop, shown only where it is offered ([screenStops]). */
    const val SCREEN_ULTRAWIDE = 4

    /** The number of Screen stops there are; [screenStops] is how many a screen and a title show. */
    const val SCREEN_COUNT = 5

    /** The shape a Screen stop keeps: [WIDE], [FOUR_THREE] or [ULTRAWIDE]. */
    fun screenShape(mode: Int): Int =
        if (mode >= SCREEN_ULTRAWIDE) ULTRAWIDE else (mode / 2).coerceIn(WIDE, FOUR_THREE)

    /** Whether a Screen stop stretches the picture to the edges. */
    fun screenFill(mode: Int): Boolean = mode < SCREEN_ULTRAWIDE && mode % 2 == 1

    /** The Screen stop for a shape and a fill choice. */
    fun screenMode(shape: Int, fill: Boolean): Int =
        if (shape == ULTRAWIDE) SCREEN_ULTRAWIDE else shape.coerceIn(WIDE, FOUR_THREE) * 2 + (if (fill) 1 else 0)

    /**
     * How many Screen stops are shown, from [SCREEN_WIDE_FIT] up: the 16:9
     * pair, the 4:3 pair where the title has the mode ([shapes]), and
     * Ultrawide after them where the title and the screen offer it
     * ([ultrawide], which [ultrawideScreen] says).
     */
    fun screenStops(shapes: Boolean, ultrawide: Boolean): Int = when {
        !shapes -> SCREEN_WIDE_FILL + 1
        !ultrawide -> SCREEN_4_3_FILL + 1
        else -> SCREEN_COUNT
    }

    /**
     * The stop a control of [stops] stops shows for a saved one: a saved stop
     * it does not have (Ultrawide, saved on a wide screen and read on a 16:9
     * one) is the default.
     */
    fun shownMode(mode: Int, stops: Int): Int = if (mode in 0 until stops) mode else SCREEN_WIDE_FIT

    /** The shape a run has: a saved Ultrawide is 16:9 where it is not offered ([ultrawide]). */
    fun shapeOfRun(choice: Int, ultrawide: Boolean): Int = if (choice == ULTRAWIDE && !ultrawide) WIDE else choice

    /** Whether a screen of these pixels, either way up, is wider than 16:9 by more than a rounding. */
    fun isUltrawideScreen(width: Int, height: Int): Boolean {
        val short = min(width, height)
        return short > 0 && max(width, height).toFloat() / short > 16f / 9f + 0.05f
    }

    /**
     * The frame the title draws for a screen of these pixels: as wide as the
     * console's 1280, or as a small graphics chip's 960 ([small]: what
     * MW2_SMALL_GPU draws at 16:9, runtime/render_size.cpp kSmallFrame), and
     * as tall as the screen's shape makes that, a whole number of 4 rows. So an
     * ultrawide frame never has more pixels than the 16:9 one of its chip. No
     * wider than [WIDEST]: a screen beyond that has bars at the picture's sides.
     */
    fun frame(width: Int, height: Int, small: Boolean): Pair<Int, Int> {
        val wide = if (small) 960 else 1280
        val tall = (wide.toFloat() * min(width, height) / max(width, height) / 4f).roundToInt() * 4
        return wide to tall.coerceIn(ceil(wide / WIDEST / 4f).toInt() * 4, wide * 9 / 16)
    }

    /** The widest picture a title is given: beyond every phone's screen, and what its menus are still laid out in. */
    const val WIDEST = 2.6f

    /**
     * The 3D scene under [frame] on the chips the runtime draws a smaller
     * scene for at 16:9, which it only does under its own frames
     * (render::SceneAsked): as wide as that scene -- a small chip's 768, an
     * Adreno 6xx's 832 -- and of the frame's shape, so the wider view costs
     * such a chip no pixels. Null on any other chip: the frame's own scene.
     */
    fun scene(frame: Pair<Int, Int>, small: Boolean, adreno6xx: Boolean): Pair<Int, Int>? {
        val wide = if (small) 768 else if (adreno6xx) 832 else return null
        val tall = (wide.toFloat() * frame.second / frame.first / 2f).roundToInt() * 2
        return wide to tall.coerceAtLeast(300)
    }

    /**
     * The whole screen's pixels where the Ultrawide stop is offered: in a
     * title that takes a frame of another shape, on a screen wider than 16:9.
     * Null elsewhere.
     */
    fun ultrawideScreen(context: Context): Pair<Int, Int>? {
        if (!Title.hasPictureShape || !Title.hasUltrawide) return null
        val manager = context.getSystemService(WindowManager::class.java) ?: return null
        val screen = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            manager.maximumWindowMetrics.bounds.let { it.width() to it.height() }
        } else {
            val metrics = DisplayMetrics()
            @Suppress("DEPRECATION")
            manager.defaultDisplay.getRealMetrics(metrics)
            metrics.widthPixels to metrics.heightPixels
        }
        return screen.takeIf { isUltrawideScreen(it.first, it.second) }
    }

    /**
     * The switches, in the order [GameActivity] sets them. MW2_PICTURE_43 is
     * "1" for 4:3 where the title offers it. MW2_RENDER is the frame of the
     * screen's shape for Ultrawide, where [screen] is the screen that offers
     * it ([ultrawideScreen]; null where it is not offered), and MW2_SCENE the
     * scene under it on a chip that has a smaller one ([scene]). Every other
     * choice gives them null, a name the app takes out of the run's
     * environment: a run after an Ultrawide one draws the console's frame
     * again, and the player's own MW2_RENDER or MW2_SCENE in the .env beside
     * the game folder still counts, which a name set empty would hide
     * (runtime/settings.cpp skips a line whose name the process has).
     */
    fun forRun(
        choice: Int, offered: Boolean, screen: Pair<Int, Int>? = null, small: Boolean = false, adreno6xx: Boolean = false,
    ): List<Pair<String, String?>> {
        val frame = screen?.takeIf { offered && choice == ULTRAWIDE }?.let { frame(it.first, it.second, small) }
        val scene = frame?.let { scene(it, small, adreno6xx) }
        return listOf(
            NAME to if (offered && choice == FOUR_THREE) "1" else "",
            FRAME to frame?.let { "${it.first}x${it.second}" },
            SCENE to scene?.let { "${it.first}x${it.second}" },
        )
    }

    /**
     * The shape of the surface the renderer is given when the picture fills
     * the screen: the picture's own, 16:9 or 4:3, so that Fill screen
     * stretches the picture and not black bars (GameActivity.surfaceSize).
     * An Ultrawide run's picture has the screen's shape and is not stretched.
     */
    fun surfaceAspect(choice: Int, offered: Boolean): Float =
        if (offered && choice == FOUR_THREE) 4f / 3f else 16f / 9f
}
