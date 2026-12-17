package com.mw2.recomp

import kotlin.math.ceil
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

/**
 * Where the closed pill stands so that it lies over no control the player touches. The place the player chose
 * is where it goes ([PillSpot.anchor]); if a visible touch control or the Menu button is under it, it moves
 * to the nearest spot on the glass that is clear ([PillSpot.clear]). The open card does not move: it is a
 * dialog the player opened and it is drawn above the touch layer and the Menu button, so it may cover them.
 * Worked out here, without a phone: StatsPlaceTest has the screens.
 */

/** A left and top corner, in pixels of the screen. */
data class Spot(val left: Int, val top: Int)

/** An area of the screen, in pixels: the edges as coordinates, not margins. */
data class Area(val left: Int, val top: Int, val right: Int, val bottom: Int)

/**
 * Something to keep clear of: the rectangle from ([left], [top]) to ([right], [bottom]) grown by [round] all
 * round, with round corners. A round button is a rectangle of no size (its centre) grown by its radius, and
 * the Menu button is its own rectangle grown by a small gap.
 */
data class Keepout(val left: Float, val top: Float, val right: Float, val bottom: Float, val round: Float) {
    /** Whether the box from ([boxLeft], [boxTop]) with the given size lies over this. */
    fun overlaps(boxLeft: Float, boxTop: Float, boxWidth: Float, boxHeight: Float): Boolean {
        val dx = max(0f, max(left - (boxLeft + boxWidth), boxLeft - right))
        val dy = max(0f, max(top - (boxTop + boxHeight), boxTop - bottom))
        return dx * dx + dy * dy < round * round
    }

    companion object {
        /** A round control of [radius] around ([x], [y]), with [slack] of room beyond its edge. */
        fun disc(x: Float, y: Float, radius: Float, slack: Float) = Keepout(x, y, x, y, radius + slack)
    }
}

/** The two functions that place the pill. */
object PillSpot {
    /** Where the pill of [width] by [height] stands at the place [frame] holds it to, on a screen [screenWidth] by [screenHeight]. */
    fun anchor(frame: StatsPlace.Frame, width: Int, height: Int, screenWidth: Int, screenHeight: Int): Spot {
        val left = when (frame.horizontal) {
            StatsPlace.Horizontal.LEFT -> frame.leftPx
            StatsPlace.Horizontal.CENTER -> (screenWidth - width) / 2
            StatsPlace.Horizontal.RIGHT -> screenWidth - frame.rightPx - width
        }
        val top = if (frame.vertical == StatsPlace.Vertical.TOP) frame.topPx else screenHeight - frame.bottomPx - height
        return Spot(left, top)
    }

    /**
     * [anchor] itself if the box of [width] by [height] there is over none of [keepouts]; else the clear spot
     * inside [area] nearest to it among those tried: the anchor's row and column, and the spots where the box
     * lies just clear of one edge of a keepout, each across, each down, and every pair of them. If none is
     * clear (the touch controls fill the glass) the anchor stands.
     */
    fun clear(anchor: Spot, width: Int, height: Int, area: Area, keepouts: List<Keepout>): Spot {
        fun free(left: Int, top: Int) = keepouts.none { it.overlaps(left.toFloat(), top.toFloat(), width.toFloat(), height.toFloat()) }
        if (free(anchor.left, anchor.top)) return anchor
        val maxLeft = area.right - width
        val maxTop = area.bottom - height
        if (maxLeft < area.left || maxTop < area.top) return anchor
        val lefts = sortedSetOf(anchor.left.coerceIn(area.left, maxLeft))
        val tops = sortedSetOf(anchor.top.coerceIn(area.top, maxTop))
        for (k in keepouts) {
            lefts += ceil(k.left - k.round - width).toInt().coerceIn(area.left, maxLeft)
            lefts += ceil(k.right + k.round).toInt().coerceIn(area.left, maxLeft)
            tops += ceil(k.top - k.round - height).toInt().coerceIn(area.top, maxTop)
            tops += ceil(k.bottom + k.round).toInt().coerceIn(area.top, maxTop)
        }
        var best: Spot? = null
        var bestDistance = Long.MAX_VALUE
        for (left in lefts) for (top in tops) {
            val dx = (left - anchor.left).toLong()
            val dy = (top - anchor.top).toLong()
            // Sliding along the edge the pill is held to costs less than leaving it: the counter stays at its edge.
            val distance = dx * dx + 4 * dy * dy
            if (distance < bestDistance && free(left, top)) {
                best = Spot(left, top)
                bestDistance = distance
            }
        }
        return best ?: anchor
    }
}

/**
 * Where the closed pill stands while its text changes. The text is rebuilt every tick and its width comes and
 * goes ("· held by the graphics chip", "· shaders 40%", "· LAN: 2"), so a spot chosen from the width of the
 * moment would hop between the corner and a moved spot each time the text crossed the width of a control.
 * Instead the spot is chosen for the widest (and tallest) pill seen since the place, the touch controls, the
 * Menu button or the screen last changed, and the pill is held to the edge its place keeps it to inside that
 * box: left edge for a left place, right edge for a right one, centred for a centre one. Whatever the text
 * does, the pill moves at most when it grows beyond what was seen, and not at all when it shrinks.
 */
class PillSpotter {
    private var key: Any? = null
    private var widest = 0
    private var tallest = 0

    /**
     * The spot of the pill of [pillWidth] by [pillHeight] now, or null where the widest pill seen stands clear at
     * the place's own corner (the pill is then held there by the place's gravity). [area], [keepouts], [frame] and
     * the screen size are what the widest pill is kept clear of; a change in any of them starts the count again.
     */
    fun spot(
        frame: StatsPlace.Frame, pillWidth: Int, pillHeight: Int, screenWidth: Int, screenHeight: Int,
        area: Area, keepouts: List<Keepout>,
    ): Spot? {
        val now = listOf(frame, screenWidth, screenHeight, area, keepouts)
        if (now != key) {
            key = now
            widest = 0
            tallest = 0
        }
        widest = max(widest, pillWidth)
        tallest = max(tallest, pillHeight)
        val anchor = PillSpot.anchor(frame, widest, tallest, screenWidth, screenHeight)
        val box = PillSpot.clear(anchor, widest, tallest, area, keepouts)
        if (box == anchor) return null
        val left = when (frame.horizontal) {
            StatsPlace.Horizontal.LEFT -> box.left
            StatsPlace.Horizontal.CENTER -> box.left + (widest - pillWidth) / 2
            StatsPlace.Horizontal.RIGHT -> box.left + widest - pillWidth
        }
        val top = if (frame.vertical == StatsPlace.Vertical.TOP) box.top else box.top + tallest - pillHeight
        return Spot(left, top)
    }
}
