package com.mw2.recomp

import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt

/**
 * Where the performance counter (the pill with the frame rate, and the card a tap opens) sits on the
 * game's screen: one of six places, chosen in Settings or in the game's menu. The first, top left, is
 * where it always was and is what a player who never chose gets.
 *
 * Six places and not a free drag, because the card is 320 dp wide and tall: wherever it is put it has
 * to open without running off the glass, and an anchor with margins does that on every screen, in
 * landscape of any width (a 16:9 phone, an Ultrawide one) with no arithmetic in the touch handler.
 * What is worked out here, without a phone: the margins from the screen's safe area (a camera cut-out
 * on a short edge), the room the Menu button takes at the top right, and the card's width on a narrow
 * screen ([frame]). StatsPlaceTest has the screens.
 */
object StatsPlace {
    const val TOP_LEFT = 0
    const val TOP_CENTER = 1
    const val TOP_RIGHT = 2
    const val BOTTOM_LEFT = 3
    const val BOTTOM_CENTER = 4
    const val BOTTOM_RIGHT = 5

    /** How many places there are; a saved number outside 0 until COUNT is not one of them. */
    const val COUNT = 6

    /** Top left: where the counter was before it could be moved. */
    const val DEFAULT = TOP_LEFT

    /** Where the choice lives in the preferences file. */
    const val KEY = "statsPlace"

    /** Distances from the screen's edge to the counter, as before the choice existed (dp). */
    const val SIDE_DP = 8
    const val TOP_DP = 6
    const val BOTTOM_DP = 6

    /** The space between the counter and the Menu button it is put beside (dp). */
    const val GAP_DP = 8

    /** The card's width (dp), as it always was; narrower where the screen has not that much room. */
    const val CARD_DP = 320

    /** The least height (dp) the open card is given, however short the screen: room for its title and a few lines. */
    const val MIN_CARD_HEIGHT_DP = 96

    /** A saved number that is not a place (an older or a damaged file) is the default. */
    fun valid(saved: Int): Int = if (saved in 0 until COUNT) saved else DEFAULT

    /**
     * Where a player who never chose finds the counter: the corner at the start of the line, as the
     * layout gave it before places existed (marginStart). The top left, unless the layout runs right
     * to left (Arabic): there the start is the right, and the Menu button is at the left.
     */
    fun default(rtl: Boolean): Int = if (rtl) TOP_RIGHT else TOP_LEFT

    /** A saved number as a place: itself where it is one, else [default] (nothing saved, an older or a damaged file). */
    fun resolve(saved: Int, rtl: Boolean): Int = if (saved in 0 until COUNT) saved else default(rtl)

    /** Left, centre or right of the glass as the player sees it, not as the layout direction reads it. */
    enum class Horizontal { LEFT, CENTER, RIGHT }
    enum class Vertical { TOP, BOTTOM }

    /** The part of each edge the screen's own hardware covers (a cut-out), in pixels. */
    data class Insets(val left: Int, val top: Int, val right: Int, val bottom: Int) {
        companion object {
            val NONE = Insets(0, 0, 0, 0)
        }
    }

    /**
     * Where the container goes: which edge it is held to, the margins in pixels (the one on the
     * side it is not held to is 0), the width the open card takes and the most height it may take.
     */
    data class Frame(
        val horizontal: Horizontal,
        val vertical: Vertical,
        val leftPx: Int,
        val topPx: Int,
        val rightPx: Int,
        val bottomPx: Int,
        val cardWidthPx: Int,
        val cardMaxHeightPx: Int,
    )

    fun horizontalOf(place: Int): Horizontal = when (valid(place)) {
        TOP_CENTER, BOTTOM_CENTER -> Horizontal.CENTER
        TOP_RIGHT, BOTTOM_RIGHT -> Horizontal.RIGHT
        else -> Horizontal.LEFT
    }

    fun verticalOf(place: Int): Vertical = when (valid(place)) {
        BOTTOM_LEFT, BOTTOM_CENTER, BOTTOM_RIGHT -> Vertical.BOTTOM
        else -> Vertical.TOP
    }

    /**
     * The frame for [place] on a screen [screenWidthPx] wide with [density] pixels to the dp.
     * [safe] is the cut-out. [menuReservePx] is how far the Menu button reaches in from its edge
     * (its margin and its width), 0 where it is hidden, and [menuOnRight] says which edge that is
     * (the right, unless the layout runs right to left): a counter in the top corner of that edge
     * sits beside the button, not under it. With no cut-out the top left is the old 8 dp and 6 dp.
     * [screenHeightPx] bounds the open card's height ([Frame.cardMaxHeightPx]).
     */
    fun frame(
        place: Int,
        density: Float,
        screenWidthPx: Int,
        screenHeightPx: Int,
        safe: Insets,
        menuReservePx: Int,
        menuOnRight: Boolean = true,
    ): Frame {
        fun dp(value: Int) = (value * density).roundToInt()
        var left = dp(SIDE_DP) + safe.left
        var right = dp(SIDE_DP) + safe.right
        val top = dp(TOP_DP) + safe.top
        val bottom = dp(BOTTOM_DP) + safe.bottom
        val horizontal = horizontalOf(place)
        val vertical = verticalOf(place)
        if (vertical == Vertical.TOP && menuReservePx > 0) {
            if (horizontal == Horizontal.RIGHT && menuOnRight) right = max(right, menuReservePx + dp(GAP_DP))
            if (horizontal == Horizontal.LEFT && !menuOnRight) left = max(left, menuReservePx + dp(GAP_DP))
        }
        // The card keeps clear of the cut-out on both sides, wherever it hangs from.
        val room = screenWidthPx - left - right
        // A card of less than a quarter of its width is no card: below that the screen is not a phone's.
        val card = min(dp(CARD_DP), room).coerceAtLeast(dp(CARD_DP) / 4)
        // Held to the one edge it hangs from, so the other margin is not the container's to keep.
        if (horizontal == Horizontal.LEFT) right = 0
        if (horizontal == Horizontal.RIGHT) left = 0
        // Tall as the screen is, less the same gap at both edges: the open card is about 27 lines, which on a
        // phone 445 dp tall is more than the glass has; what does not fit scrolls inside the card.
        val roomHeight = screenHeightPx - top - bottom
        val cardHeight = roomHeight.coerceAtLeast(dp(MIN_CARD_HEIGHT_DP))
        return Frame(
            horizontal, vertical, left, if (vertical == Vertical.TOP) top else 0, right,
            if (vertical == Vertical.BOTTOM) bottom else 0, card, cardHeight,
        )
    }
}

/**
 * The saved choice of [StatsPlace]: an int in the preferences file under [StatsPlace.KEY]. Kept apart
 * from Prefs' file so it is checked without a phone: [Ints] is what Prefs gives it.
 */
class StatsPlaceSetting(private val ints: Ints, private val rtl: Boolean = false) {

    /** Where the number lives: Prefs' file, or a map in a test. */
    interface Ints {
        fun get(key: String, default: Int): Int
        fun set(key: String, value: Int)
    }

    /** The place chosen; where none was (or the saved number is not a place) the default for the layout direction. */
    var place: Int
        get() = StatsPlace.resolve(ints.get(StatsPlace.KEY, -1), rtl)
        set(value) = ints.set(StatsPlace.KEY, StatsPlace.resolve(value, rtl))
}
