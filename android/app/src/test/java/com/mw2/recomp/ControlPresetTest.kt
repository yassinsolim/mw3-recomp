package com.mw2.recomp

import kotlin.math.hypot
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/** The editor's presets on the screens phones have, what they leave the player's, and a saved layout read again. */
class ControlPresetTest {
    private class Screen(val width: Float, val height: Float)

    // 360 dp is as low as a phone's landscape gets; the last is a small 20:9 screen with large text.
    private val screens = listOf(Screen(640f, 360f), Screen(800f, 360f), Screen(731f, 411f), Screen(915f, 412f))

    private fun of(preset: ControlPreset) = ControlLayout.defaults().apply { place(preset.spots) }

    @Test
    fun everyPresetPlacesEveryControl() {
        val ids = ControlLayout.defaults().elements.map { it.id }.toSet()
        for (preset in ControlPreset.values()) assertEquals(preset.name, ids, preset.spots.keys)
    }

    @Test
    fun aPresetsControlsStayOnTheGlassAndApart() {
        for (preset in listOf(ControlPreset.COMPACT, ControlPreset.CLAW)) for (screen in screens) {
            // The hidden ones too: a player may turn any of them on.
            val drawn = of(preset).elements.filter { it.adjustable }
            for (one in drawn) {
                val x = one.xFrac * screen.width
                val y = one.yFrac * screen.height
                val radius = one.sizeDp / 2f
                assertTrue(
                    "$preset ${one.id} on ${screen.width}x${screen.height}",
                    x >= radius && x <= screen.width - radius && y >= radius && y <= screen.height - radius,
                )
                for (other in drawn) {
                    if (other === one) continue
                    val apart = hypot(x - other.xFrac * screen.width, y - other.yFrac * screen.height)
                    assertTrue(
                        "$preset ${one.id} over ${other.id} on ${screen.width}x${screen.height}",
                        apart >= radius + other.sizeDp / 2f,
                    )
                }
            }
        }
    }

    @Test
    fun theClawHasAimFireJumpAndCrouchAlongTheTop() {
        val claw = of(ControlPreset.CLAW)
        for (id in listOf("lt", "rt", "a", "b")) assertTrue(id, claw.find(id)!!.yFrac < 0.2f)
    }

    @Test
    fun aPresetLeavesWhatThePlayerSetAndDefaultUndoesItsPlaces() {
        val layout = ControlLayout.defaults()
        layout.find("a")!!.apply { alpha = 0.9f; visible = false; toggle = true }
        layout.find("look")!!.xFrac = 0.25f
        layout.place(ControlPreset.CLAW.spots)
        layout.find("a")!!.let { assertTrue(it.alpha == 0.9f && !it.visible && it.toggle) }
        // The buttons of a preset are for a right thumb, and the look area with them.
        assertEquals(0.75f, layout.find("look")!!.xFrac, 0f)
        layout.place(ControlPreset.DEFAULT.spots)
        for (fresh in ControlLayout.defaults().elements) {
            val one = layout.find(fresh.id)!!
            assertEquals(fresh.id, listOf(fresh.xFrac, fresh.yFrac, fresh.sizeDp), listOf(one.xFrac, one.yFrac, one.sizeDp))
        }
    }

    @Test
    fun everyControlIsScaledFromTheSameStartAndStaysInItsRange() {
        val layout = ControlLayout.defaults()
        val start = layout.spots()
        for (progress in listOf(100, 0, 73, ControlLayout.UNSCALED)) layout.place(start, ControlLayout.scaleAt(progress))
        for (element in layout.elements) assertEquals(element.id, start.getValue(element.id).sizeDp, element.sizeDp, 0f)
        layout.place(start, 100f)
        for (element in layout.elements.filter { it.adjustable }) assertEquals(ControlLayout.MAX_SIZE_DP, element.sizeDp, 0f)
        layout.place(start, 0f)
        for (element in layout.elements.filter { it.adjustable }) assertEquals(ControlLayout.MIN_SIZE_DP, element.sizeDp, 0f)
        layout.fadeAll(0f)
        assertEquals(ControlLayout.MIN_ALPHA, layout.meanAlpha(), 0.0001f)
        // Not drawn in play, and so not the slider's.
        assertEquals(0f, layout.find("look")!!.alpha, 0f)
    }

    @Test
    fun aControlIsKeptClearOfTheEdgesAndOfACutOut() {
        assertEquals(130f, ControlLayout.keepInside(-40f, 50f, 80f, 2400f), 0f)
        assertEquals(2350f, ControlLayout.keepInside(9000f, 50f, 80f, 2400f), 0f)
        assertEquals(700f, ControlLayout.keepInside(700f, 50f, 80f, 2400f), 0f)
        // Larger than there is room for.
        assertEquals(50f, ControlLayout.keepInside(0f, 80f, 0f, 100f), 0f)
    }

    @Test
    fun aSavedLayoutIsReadAsItWasAndADamagedOneIsTheDefaults() {
        val layout = of(ControlPreset.COMPACT)
        layout.find("rt")!!.apply { xFrac = 0.5f; alpha = 0.8f; toggle = true; visible = false }
        layout.find("look")!!.alpha = ControlLayout.MIN_ALPHA   // the least that is read; it is never drawn
        assertEquals(layout.elements, ControlLayout.fromJson(layout.toJson()).elements)
        for (text in listOf("", "{", "[]", "{}", """{"version":1,"elements":[{"id":"a","x":0.5}]}""")) {
            assertEquals(text, ControlLayout.defaults().elements, ControlLayout.fromJson(text).elements)
        }
        // Out of range, unknown and missing.
        val read = ControlLayout.fromJson("""{"version":3,"elements":[{"id":"a","x":7,"size":1,"alpha":0},{"id":"gone","x":0.1}]}""")
        val a = read.find("a")!!
        assertEquals(listOf(0.98f, 32f, ControlLayout.MIN_ALPHA), listOf(a.xFrac, a.sizeDp, a.alpha))
        assertEquals(ControlLayout.defaults().elements.drop(1).filter { it.id != "a" }, read.elements.drop(1).filter { it.id != "a" })
    }

    @Test
    fun aVersionTwoLayoutKeepsItsPlacesAndHidesTheRightStick() {
        val read = ControlLayout.fromJson(
            """{"version":2,"elements":[{"id":"b","x":0.4,"y":0.3},{"id":"right_stick","visible":true}]}""",
        )
        assertEquals(0.4f, read.find("b")!!.xFrac, 0f)
        assertEquals(false, read.find("right_stick")!!.visible)
    }
}
