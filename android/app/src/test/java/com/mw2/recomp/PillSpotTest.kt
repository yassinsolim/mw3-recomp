package com.mw2.recomp

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Where the closed counter pill stands over the touch controls: at the place the player chose where that is
 * clear, else on the nearest clear spot of the glass. The screens are the ones StatsPlaceTest uses, at density 1,
 * with the default pad and a Menu button at the top right.
 */
class PillSpotTest {

    private class Screen(val name: String, val width: Int, val height: Int)

    private val screens = listOf(
        Screen("16:9, 640 by 360 dp", 640, 360),
        Screen("20:9, 800 by 360 dp", 800, 360),
        Screen("16:9, 731 by 411 dp", 731, 411),
    )

    /** The short pill ("60 FPS · 16.7 ms ▾") and the long one ("... · held by the graphics chip ▾"), in dp. */
    private val pills = listOf(160 to 30, 400 to 26)

    private val slack = 2f
    private val menuWidth = 64
    private val menuHeight = 30

    private fun keepouts(screen: Screen): List<Keepout> {
        val list = ControlLayout.defaults().elements
            .filter { it.visible && it.kind != ControlKind.LOOK }
            .map { Keepout.disc(it.xFrac * screen.width, it.yFrac * screen.height, it.sizeDp / 2f, slack) }
            .toMutableList()
        list += Keepout(
            (screen.width - 6 - menuWidth).toFloat(), 6f, (screen.width - 6).toFloat(), (6 + menuHeight).toFloat(),
            StatsPlace.GAP_DP / 2f,
        )
        return list
    }

    private fun frame(place: Int, screen: Screen) =
        StatsPlace.frame(place, 1f, screen.width, screen.height, StatsPlace.Insets.NONE, 6 + menuWidth)

    private fun area(screen: Screen) = Area(
        StatsPlace.SIDE_DP, StatsPlace.TOP_DP, screen.width - StatsPlace.SIDE_DP, screen.height - StatsPlace.BOTTOM_DP,
    )

    private fun spot(place: Int, screen: Screen, width: Int, height: Int): Spot {
        val anchor = PillSpot.anchor(frame(place, screen), width, height, screen.width, screen.height)
        return PillSpot.clear(anchor, width, height, area(screen), keepouts(screen))
    }

    @Test
    fun theAnchorIsWhereThePlaceHoldsThePill() {
        val screen = screens[0]
        assertEquals(Spot(8, 6), PillSpot.anchor(frame(StatsPlace.TOP_LEFT, screen), 160, 30, 640, 360))
        assertEquals(Spot(240, 6), PillSpot.anchor(frame(StatsPlace.TOP_CENTER, screen), 160, 30, 640, 360))
        assertEquals(Spot(640 - 6 - 64 - 8 - 160, 6), PillSpot.anchor(frame(StatsPlace.TOP_RIGHT, screen), 160, 30, 640, 360))
        assertEquals(Spot(8, 360 - 6 - 30), PillSpot.anchor(frame(StatsPlace.BOTTOM_LEFT, screen), 160, 30, 640, 360))
        assertEquals(Spot(240, 360 - 6 - 30), PillSpot.anchor(frame(StatsPlace.BOTTOM_CENTER, screen), 160, 30, 640, 360))
        assertEquals(Spot(640 - 8 - 160, 360 - 6 - 30), PillSpot.anchor(frame(StatsPlace.BOTTOM_RIGHT, screen), 160, 30, 640, 360))
    }

    @Test
    fun withNothingUnderItThePillStaysAtItsPlace() {
        val screen = screens[2]
        for (place in 0 until StatsPlace.COUNT) {
            val anchor = PillSpot.anchor(frame(place, screen), 160, 30, screen.width, screen.height)
            assertEquals("$place", anchor, PillSpot.clear(anchor, 160, 30, area(screen), emptyList()))
        }
    }

    @Test
    fun aPlaceThatIsClearIsKeptAsItIs() {
        // The bottom centre of the default pad has no button under a short pill.
        for (screen in screens) {
            val anchor = PillSpot.anchor(frame(StatsPlace.BOTTOM_CENTER, screen), 160, 30, screen.width, screen.height)
            assertEquals(screen.name, anchor, spot(StatsPlace.BOTTOM_CENTER, screen, 160, 30))
        }
    }

    @Test
    fun inEveryPlaceThePillLiesOverNoControlAndNoMenuButtonAndOnTheGlass() {
        for (screen in screens) {
            for (place in 0 until StatsPlace.COUNT) {
                for ((width, height) in pills) {
                    val s = spot(place, screen, width, height)
                    val where = "place $place, pill $width by $height, ${screen.name}: $s"
                    for (k in keepouts(screen)) {
                        assertTrue("$where lies over $k", !k.overlaps(s.left.toFloat(), s.top.toFloat(), width.toFloat(), height.toFloat()))
                    }
                    val a = area(screen)
                    assertTrue(where, s.left >= a.left && s.top >= a.top && s.left + width <= a.right && s.top + height <= a.bottom)
                }
            }
        }
    }

    @Test
    fun theLongPillAtTheBottomRightSlidesLeftOfMeleeAndStaysOnTheBottomEdge() {
        // The case that was reported: the pill ran under the Melee button and cut its caption.
        val screen = screens[2]
        val anchor = PillSpot.anchor(frame(StatsPlace.BOTTOM_RIGHT, screen), 400, 26, screen.width, screen.height)
        val melee = ControlLayout.defaults().find("r3")!!
        assertTrue(
            "the anchor was over Melee",
            Keepout.disc(melee.xFrac * screen.width, melee.yFrac * screen.height, melee.sizeDp / 2f, slack)
                .overlaps(anchor.left.toFloat(), anchor.top.toFloat(), 400f, 26f),
        )
        val s = spot(StatsPlace.BOTTOM_RIGHT, screen, 400, 26)
        assertEquals(anchor.top, s.top)
        assertTrue(s.left < anchor.left)
        assertTrue(s.left + 400 <= melee.xFrac * screen.width - melee.sizeDp / 2f)
    }

    @Test
    fun theMenuButtonIsKeptClearOfToo() {
        val screen = screens[1]
        val menu = Keepout(
            (screen.width - 6 - menuWidth).toFloat(), 6f, (screen.width - 6).toFloat(), (6 + menuHeight).toFloat(), 4f,
        )
        val anchor = Spot(screen.width - 8 - 160, 6)
        val s = PillSpot.clear(anchor, 160, 30, area(screen), listOf(menu))
        assertTrue(!menu.overlaps(s.left.toFloat(), s.top.toFloat(), 160f, 30f))
        assertTrue(s != anchor)
    }

    @Test
    fun aRoundButtonIsRoundAtItsCorners() {
        // A box whose corner is at the diagonal of a circle's bounding square but outside the circle is clear.
        val disc = Keepout.disc(100f, 100f, 50f, 0f)
        assertTrue(!disc.overlaps(40f, 40f, 20f, 20f))
        assertTrue(disc.overlaps(70f, 70f, 20f, 20f))
        // Touching is not over.
        assertTrue(!disc.overlaps(150f, 100f, 20f, 20f))
    }

    @Test
    fun whereNoSpotIsClearThePlaceStands() {
        val screen = screens[0]
        val everything = Keepout(0f, 0f, screen.width.toFloat(), screen.height.toFloat(), 1f)
        val anchor = Spot(8, 6)
        assertEquals(anchor, PillSpot.clear(anchor, 160, 30, area(screen), listOf(everything)))
        // A pill wider than the glass has no spot either.
        assertEquals(anchor, PillSpot.clear(anchor, 700, 30, area(screen), listOf(Keepout.disc(10f, 10f, 40f, 0f))))
    }

    // The pill's text comes and goes; where it stands must not.

    private fun pillAt(place: Int, screen: Screen, tracker: PillSpotter, width: Int, height: Int = 26): Spot? =
        tracker.spot(frame(place, screen), width, height, screen.width, screen.height, area(screen), keepouts(screen))

    @Test
    fun whenTheTextShrinksTheSpotStaysAndTheNearEdgeStaysPut() {
        val screen = screens[2]
        // Bottom right: the long pill does not fit at the corner (Melee), the short one would.
        val spotter = PillSpotter()
        val long = pillAt(StatsPlace.BOTTOM_RIGHT, screen, spotter, 400)!!
        for (width in listOf(160, 260, 160, 399, 400)) {
            val s = pillAt(StatsPlace.BOTTOM_RIGHT, screen, spotter, width)!!
            assertEquals("width $width: the right edge", long.left + 400, s.left + width)
            assertEquals("width $width: the row", long.top, s.top)
        }
        // Top left (the default): the left edge stays.
        val left = PillSpotter()
        val longLeft = pillAt(StatsPlace.TOP_LEFT, screen, left, 400)
        val shortLeft = pillAt(StatsPlace.TOP_LEFT, screen, left, 160)
        assertEquals(longLeft, shortLeft)
        // A pill of a short text at first, then the long one: it moves once, and not back.
        val grow = PillSpotter()
        val first = pillAt(StatsPlace.BOTTOM_RIGHT, screen, grow, 160)
        val second = pillAt(StatsPlace.BOTTOM_RIGHT, screen, grow, 400)!!
        val third = pillAt(StatsPlace.BOTTOM_RIGHT, screen, grow, 160)!!
        assertEquals(second.left + 400, third.left + 160)
        assertEquals(second.top, third.top)
        assertTrue(first == null || first.left != second.left)
    }

    @Test
    fun theSpotOfTheShortPillIsWhatTheWidestSeenWouldHave() {
        // The whole point: the spot for width 400 equals the spot used for 160 once 400 was seen.
        val screen = screens[1]
        for (place in 0 until StatsPlace.COUNT) {
            val seen = PillSpotter()
            pillAt(place, screen, seen, 400)
            val alone = PillSpotter()
            val short = pillAt(place, screen, seen, 160)
            val box = pillAt(place, screen, alone, 400)
            val left = when (StatsPlace.horizontalOf(place)) {
                StatsPlace.Horizontal.LEFT -> box?.left
                StatsPlace.Horizontal.RIGHT -> box?.left?.plus(240)
                StatsPlace.Horizontal.CENTER -> box?.left?.plus(120)
            }
            assertEquals("place $place", left, short?.left)
            assertEquals("place $place", box?.top, short?.top)
        }
    }

    @Test
    fun aNewPlaceStartsTheCountAgain() {
        val screen = screens[2]
        val spotter = PillSpotter()
        pillAt(StatsPlace.BOTTOM_RIGHT, screen, spotter, 400)
        // Moved to the bottom centre, where a short pill is clear: it stands at the place, as if 400 had not been seen.
        assertEquals(null, pillAt(StatsPlace.BOTTOM_CENTER, screen, spotter, 160))
        // And back: the short pill alone at the bottom right is clear of Melee, so the corner, not the long pill's spot.
        val fresh = PillSpotter()
        assertEquals(pillAt(StatsPlace.BOTTOM_RIGHT, screen, fresh, 160), pillAt(StatsPlace.BOTTOM_RIGHT, screen, spotter, 160))
    }

    @Test
    fun aNewScreenSizeOrControlStartsTheCountAgain() {
        val spotter = PillSpotter()
        pillAt(StatsPlace.TOP_LEFT, screens[2], spotter, 400)
        val onOther = pillAt(StatsPlace.TOP_LEFT, screens[0], spotter, 160)
        assertEquals(pillAt(StatsPlace.TOP_LEFT, screens[0], PillSpotter(), 160), onOther)
        // A control moved away: what it kept the pill from is free again, and the long pill is forgotten.
        val screen = screens[2]
        val moved = PillSpotter()
        val frame = frame(StatsPlace.BOTTOM_RIGHT, screen)
        val melee = keepouts(screen).first { it.overlaps(screen.width - 8f - 400f, screen.height - 6f - 26f, 400f, 26f) }
        moved.spot(frame, 400, 26, screen.width, screen.height, area(screen), keepouts(screen))
        val without = keepouts(screen).filter { it != melee }
        val after = moved.spot(frame, 160, 26, screen.width, screen.height, area(screen), without)
        assertEquals(PillSpotter().spot(frame, 160, 26, screen.width, screen.height, area(screen), without), after)
    }
}
