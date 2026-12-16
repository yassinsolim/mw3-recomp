package com.mw2.recomp

import kotlin.math.max
import kotlin.math.min
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Where the performance counter sits: the default is the corner it always had, a saved number
 * that is no place falls back to it, the margins keep clear of a cut-out and of the Menu
 * button, and the card never asks for more than the screen has.
 */
class StatsPlaceTest {

    /** The saved ints, as a map: what the preferences file is to Prefs. */
    private class MapInts(val map: MutableMap<String, Int> = mutableMapOf()) : StatsPlaceSetting.Ints {
        override fun get(key: String, default: Int): Int = map[key] ?: default
        override fun set(key: String, value: Int) {
            map[key] = value
        }
    }

    private fun frame(
        place: Int,
        width: Int = 1920,
        height: Int = 1080,
        safe: StatsPlace.Insets = StatsPlace.Insets.NONE,
        menu: Int = 0,
        menuOnRight: Boolean = true,
    ) = StatsPlace.frame(place, 1f, width, height, safe, menu, menuOnRight)

    @Test
    fun theDefaultIsTheTopLeftAndTheKeyIsStable() {
        assertEquals(StatsPlace.TOP_LEFT, StatsPlace.DEFAULT)
        assertEquals(0, StatsPlace.DEFAULT)
        // The name a player's saved choice lives under: renaming it would lose every saved choice.
        assertEquals("statsPlace", StatsPlace.KEY)
        assertEquals(StatsPlace.DEFAULT, StatsPlaceSetting(MapInts()).place)
    }

    @Test
    fun aNumberThatIsNoPlaceIsTheDefault() {
        for (saved in listOf(-1, StatsPlace.COUNT, 99, Int.MIN_VALUE, Int.MAX_VALUE)) {
            assertEquals("$saved", StatsPlace.DEFAULT, StatsPlace.valid(saved))
        }
        for (place in 0 until StatsPlace.COUNT) assertEquals(place, StatsPlace.valid(place))
        val ints = MapInts(mutableMapOf(StatsPlace.KEY to 42))
        assertEquals(StatsPlace.DEFAULT, StatsPlaceSetting(ints).place)
    }

    @Test
    fun theChoiceIsSavedUnderTheKeyAndReadBack() {
        val ints = MapInts()
        val setting = StatsPlaceSetting(ints)
        for (place in 0 until StatsPlace.COUNT) {
            setting.place = place
            assertEquals(place, ints.map[StatsPlace.KEY])
            // A second setting over the same file, as after a restart.
            assertEquals(place, StatsPlaceSetting(ints).place)
        }
    }

    @Test
    fun aChoiceThatIsNoPlaceIsNotSaved() {
        val ints = MapInts()
        val setting = StatsPlaceSetting(ints)
        setting.place = StatsPlace.BOTTOM_CENTER
        setting.place = 17
        assertEquals(StatsPlace.DEFAULT, setting.place)
        assertEquals(StatsPlace.DEFAULT, ints.map[StatsPlace.KEY])
    }

    @Test
    fun whereTheLayoutRunsRightToLeftTheDefaultIsTheCornerAtTheStartOfTheLine() {
        // Before places existed the counter hung from marginStart: the right in Arabic, the Menu button at the left.
        assertEquals(StatsPlace.TOP_RIGHT, StatsPlace.default(rtl = true))
        assertEquals(StatsPlace.TOP_LEFT, StatsPlace.default(rtl = false))
        assertEquals(StatsPlace.TOP_RIGHT, StatsPlaceSetting(MapInts(), rtl = true).place)
        assertEquals(StatsPlace.TOP_RIGHT, StatsPlaceSetting(MapInts(mutableMapOf(StatsPlace.KEY to 42)), rtl = true).place)
        // A choice is a physical place in either direction, the top left included.
        val ints = MapInts()
        StatsPlaceSetting(ints, rtl = true).place = StatsPlace.TOP_LEFT
        assertEquals(StatsPlace.TOP_LEFT, StatsPlaceSetting(ints, rtl = true).place)
    }

    @Test
    fun theCardNeverShrinksBelowAQuarterOfItsWidth() {
        // A screen that leaves almost nothing: the card keeps its floor of CARD_DP / 4 dp.
        val narrow = frame(StatsPlace.DEFAULT, width = 40)
        assertEquals(StatsPlace.CARD_DP / 4, narrow.cardWidthPx)
    }

    @Test
    fun theDefaultKeepsTheOldMarginsAndTheOldCard() {
        val f = frame(StatsPlace.DEFAULT)
        assertEquals(StatsPlace.Horizontal.LEFT, f.horizontal)
        assertEquals(StatsPlace.Vertical.TOP, f.vertical)
        assertEquals(8, f.leftPx)
        assertEquals(6, f.topPx)
        assertEquals(0, f.rightPx)
        assertEquals(0, f.bottomPx)
        assertEquals(320, f.cardWidthPx)
    }

    @Test
    fun marginsFollowTheDensity() {
        val f = StatsPlace.frame(StatsPlace.DEFAULT, 2.5f, 1920, 1080, StatsPlace.Insets.NONE, 0)
        assertEquals(20, f.leftPx)
        assertEquals(15, f.topPx)
        assertEquals(800, f.cardWidthPx)
    }

    @Test
    fun theOpenCardEndsOnTheGlassInEveryPlaceAtEveryDensity() {
        // The K56 that showed the card cut off: 1920 by 1080 px at 388 dpi, 445 dp tall. The card is
        // about 27 lines and does not fit, so it is bounded to the glass and scrolls inside.
        for ((density, widthPx, heightPx) in listOf(
            Triple(2.425f, 1920, 1080), Triple(1f, 640, 360), Triple(2.625f, 2160, 1080), Triple(3.5f, 2400, 1080),
        )) {
            for (place in 0 until StatsPlace.COUNT) {
                val f = StatsPlace.frame(place, density, widthPx, heightPx, StatsPlace.Insets.NONE, 0)
                val used = f.topPx + f.bottomPx
                assertTrue("$place at $density: card ${f.cardMaxHeightPx} with margin $used", f.cardMaxHeightPx + used <= heightPx)
                assertTrue(f.cardMaxHeightPx > 0)
                // The card sits the same gap from the far edge as from its own: nothing touches the glass's edge.
                val gap = Math.round(StatsPlace.TOP_DP * density)
                assertEquals("$place", heightPx - 2 * gap, f.cardMaxHeightPx)
            }
        }
    }

    @Test
    fun aCutOutAtTheTopOrBottomShortensTheCard() {
        val plain = StatsPlace.frame(StatsPlace.TOP_LEFT, 1f, 800, 360, StatsPlace.Insets.NONE, 0)
        assertEquals(360 - 6 - 6, plain.cardMaxHeightPx)
        // A cut-out on the short edge at the top and a gesture bar at the bottom: the card stays clear of both.
        val cut = StatsPlace.frame(StatsPlace.BOTTOM_RIGHT, 1f, 800, 360, StatsPlace.Insets(0, 30, 0, 20), 0)
        assertEquals(360 - (6 + 30) - (6 + 20), cut.cardMaxHeightPx)
    }

    @Test
    fun aScreenTooShortForACardStillGivesItAFloor() {
        val f = StatsPlace.frame(StatsPlace.DEFAULT, 1f, 800, 50, StatsPlace.Insets.NONE, 0)
        assertEquals(StatsPlace.MIN_CARD_HEIGHT_DP, f.cardMaxHeightPx)
        val taller = StatsPlace.frame(StatsPlace.DEFAULT, 2f, 800, 50, StatsPlace.Insets.NONE, 0)
        assertEquals(2 * StatsPlace.MIN_CARD_HEIGHT_DP, taller.cardMaxHeightPx)
    }

    @Test
    fun theCardsHeightDoesNotDependOnTheLayoutDirectionOrTheMenuButton() {
        for (place in 0 until StatsPlace.COUNT) {
            val plain = frame(place).cardMaxHeightPx
            assertEquals("$place", plain, frame(place, menu = 70).cardMaxHeightPx)
            assertEquals("$place", plain, frame(place, menu = 70, menuOnRight = false).cardMaxHeightPx)
        }
    }

    @Test
    fun everyPlaceHangsFromOneEdgeOnlyAndTheOtherMarginIsZero() {
        for (place in 0 until StatsPlace.COUNT) {
            val f = frame(place)
            when (f.horizontal) {
                StatsPlace.Horizontal.LEFT -> assertEquals(0, f.rightPx)
                StatsPlace.Horizontal.RIGHT -> assertEquals(0, f.leftPx)
                StatsPlace.Horizontal.CENTER -> assertTrue(f.leftPx > 0 && f.rightPx > 0)
            }
            if (f.vertical == StatsPlace.Vertical.TOP) assertEquals(0, f.bottomPx) else assertEquals(0, f.topPx)
        }
        assertEquals(StatsPlace.Horizontal.CENTER, StatsPlace.horizontalOf(StatsPlace.TOP_CENTER))
        assertEquals(StatsPlace.Horizontal.RIGHT, StatsPlace.horizontalOf(StatsPlace.BOTTOM_RIGHT))
        assertEquals(StatsPlace.Vertical.BOTTOM, StatsPlace.verticalOf(StatsPlace.BOTTOM_LEFT))
        assertEquals(StatsPlace.Vertical.TOP, StatsPlace.verticalOf(StatsPlace.TOP_RIGHT))
        // A number that is no place is read as the default.
        assertEquals(StatsPlace.Horizontal.LEFT, StatsPlace.horizontalOf(-3))
    }

    @Test
    fun aCutOutPushesTheCounterInOnItsOwnEdges() {
        val safe = StatsPlace.Insets(left = 90, top = 30, right = 110, bottom = 20)
        val topLeft = frame(StatsPlace.TOP_LEFT, safe = safe)
        assertEquals(8 + 90, topLeft.leftPx)
        assertEquals(6 + 30, topLeft.topPx)
        val bottomRight = frame(StatsPlace.BOTTOM_RIGHT, safe = safe)
        assertEquals(8 + 110, bottomRight.rightPx)
        assertEquals(6 + 20, bottomRight.bottomPx)
        // Centred: both sides are kept, so the card cannot reach under either.
        val centre = frame(StatsPlace.TOP_CENTER, safe = safe)
        assertEquals(8 + 90, centre.leftPx)
        assertEquals(8 + 110, centre.rightPx)
    }

    @Test
    fun theTopRightSitsBesideTheMenuButtonNotUnderIt() {
        // The button: 6 dp from the edge and 64 dp wide.
        val withMenu = frame(StatsPlace.TOP_RIGHT, menu = 70)
        assertEquals(70 + 8, withMenu.rightPx)
        val without = frame(StatsPlace.TOP_RIGHT, menu = 0)
        assertEquals(8, without.rightPx)
        // A cut-out wider than the button's reach wins.
        val wide = frame(StatsPlace.TOP_RIGHT, safe = StatsPlace.Insets(0, 0, 200, 0), menu = 70)
        assertEquals(208, wide.rightPx)
    }

    @Test
    fun theMenuButtonOnlyMovesTheCornerItIsIn() {
        for (place in listOf(StatsPlace.TOP_LEFT, StatsPlace.TOP_CENTER, StatsPlace.BOTTOM_LEFT,
            StatsPlace.BOTTOM_CENTER, StatsPlace.BOTTOM_RIGHT)) {
            assertEquals("$place", frame(place, menu = 0), frame(place, menu = 70))
        }
        // Right to left: the button is at the left, and so the corner beside it.
        assertEquals(70 + 8, frame(StatsPlace.TOP_LEFT, menu = 70, menuOnRight = false).leftPx)
        assertEquals(8, frame(StatsPlace.TOP_RIGHT, menu = 70, menuOnRight = false).rightPx)
        assertEquals(8, frame(StatsPlace.TOP_LEFT, menu = 0, menuOnRight = false).leftPx)
    }

    @Test
    fun theCardNeverAsksForMoreThanTheScreenHas() {
        for (place in 0 until StatsPlace.COUNT) {
            for (width in listOf(640, 800, 731, 480, 360)) {
                val f = frame(place, width = width)
                val room = width - 2 * 8
                assertTrue("$place at $width", f.cardWidthPx <= max(room, 320 / 4))
                assertTrue(f.cardWidthPx <= 320)
                assertTrue(f.cardWidthPx >= 320 / 4)
            }
        }
        // A screen with less room than the card: the card takes what is there.
        assertEquals(300 - 2 * 8, frame(StatsPlace.TOP_LEFT, width = 300).cardWidthPx)
    }

    @Test
    fun aCutOutOnTheFarSideNarrowsTheCardToo() {
        // Hung from the left, with a cut-out at the right edge: the card stops short of it.
        val f = frame(StatsPlace.TOP_LEFT, width = 400, safe = StatsPlace.Insets(0, 0, 120, 0))
        assertEquals(400 - 8 - (8 + 120), f.cardWidthPx)
    }

    // The default on-screen pad, and the places the counter may take over it.

    private class Screen(val name: String, val width: Float, val height: Float)

    private val screens = listOf(
        Screen("16:9, 640 by 360 dp", 640f, 360f),
        Screen("20:9, 800 by 360 dp", 800f, 360f),
        Screen("16:9, 731 by 411 dp", 731f, 411f),
    )

    /** The counter's closed pill, as wide and tall as the most it is ever: a box to test against, in dp. */
    private val pillWidth = 160f
    private val pillHeight = 30f

    /** The box of the pill at [place] on [screen], in dp (density 1, no cut-out, no Menu button). */
    private fun pillBox(place: Int, screen: Screen): FloatArray {
        val f = frame(place, width = screen.width.toInt())
        val left = when (f.horizontal) {
            StatsPlace.Horizontal.LEFT -> f.leftPx.toFloat()
            StatsPlace.Horizontal.CENTER -> (screen.width - pillWidth) / 2f
            StatsPlace.Horizontal.RIGHT -> screen.width - f.rightPx - pillWidth
        }
        val top = if (f.vertical == StatsPlace.Vertical.TOP) f.topPx.toFloat() else screen.height - f.bottomPx - pillHeight
        return floatArrayOf(left, top, left + pillWidth, top + pillHeight)
    }

    private fun touches(box: FloatArray, control: ControlElement, screen: Screen): Boolean {
        val cx = control.xFrac * screen.width
        val cy = control.yFrac * screen.height
        val nearestX = min(max(cx, box[0]), box[2])
        val nearestY = min(max(cy, box[1]), box[3])
        val r = control.sizeDp / 2f
        return (cx - nearestX) * (cx - nearestX) + (cy - nearestY) * (cy - nearestY) < r * r
    }

    @Test
    fun everyPlaceStaysOnTheGlass() {
        for (screen in screens) {
            for (place in 0 until StatsPlace.COUNT) {
                val box = pillBox(place, screen)
                assertTrue(
                    "place $place runs off a screen of ${screen.name}",
                    box[0] >= 0f && box[1] >= 0f && box[2] <= screen.width && box[3] <= screen.height,
                )
            }
        }
    }

    @Test
    fun theBottomCentreLiesOverNoButtonOfTheDefaultPad() {
        for (screen in screens) {
            val box = pillBox(StatsPlace.BOTTOM_CENTER, screen)
            // The look area is the whole right half to swipe in, not a button: a counter over it takes no tap away.
            for (control in ControlLayout.defaults().elements.filter { it.visible && it.kind != ControlKind.LOOK }) {
                assertTrue(
                    "${control.id} lies under the counter at the bottom centre of a screen of ${screen.name}",
                    !touches(box, control, screen),
                )
            }
        }
    }
}
