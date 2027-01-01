package com.mw2.recomp

import android.os.SystemClock
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.SeekBar
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/** The editor as Settings opens it, without the game: its strip, a finger on the real overlay, and the file it leaves. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w800dp-h360dp-land")
class TouchEditorTest {
    private val activity = Robolectric.buildActivity(TouchLayoutActivity::class.java).setup().get()
    private val overlay = find(activity.window.decorView)!!
    private val panel: View = activity.findViewById<View>(R.id.edit_title).parent as View

    private fun find(view: View): TouchOverlayView? = when (view) {
        is TouchOverlayView -> view
        is ViewGroup -> (0 until view.childCount).firstNotNullOfOrNull { find(view.getChildAt(it)) }
        else -> null
    }

    private fun touch(action: Int, x: Float, y: Float) {
        val now = SystemClock.uptimeMillis()
        val event = MotionEvent.obtain(now, now, action, x, y, 0)
        overlay.onTouchEvent(event)
        event.recycle()
    }

    private fun saved() = ControlLayout.load(activity)

    @Test
    fun aControlDraggedOffTheScreenStopsAtItsEdgeClearOfTheCutOutAndIsSaved() {
        overlay.cutout = StatsPlace.Insets(40, 0, 0, 0)
        val stick = overlay.layout.find("stick")!!
        val radius = stick.sizeDp * activity.resources.displayMetrics.density / 2f
        touch(MotionEvent.ACTION_DOWN, stick.xFrac * overlay.width, stick.yFrac * overlay.height)
        assertEquals(View.VISIBLE, panel.visibility)
        touch(MotionEvent.ACTION_MOVE, -500f, 5000f)
        assertEquals("the strip is out of the way of a drag", View.INVISIBLE, panel.visibility)
        touch(MotionEvent.ACTION_UP, -500f, 5000f)
        assertEquals(View.VISIBLE, panel.visibility)
        val kept = saved().find("stick")!!
        assertEquals(40f + radius, kept.xFrac * overlay.width, 1f)
        assertEquals(overlay.height - radius, kept.yFrac * overlay.height, 1f)
    }

    @Test
    fun aPresetAndResetOneAreSavedAtOnce() {
        activity.findViewById<Button>(R.id.edit_preset_claw).performClick()
        assertEquals(ControlPreset.CLAW.spots.getValue("a").y, saved().find("a")!!.yFrac, 0.001f)
        overlay.select(overlay.layout.find("a"))
        activity.findViewById<Button>(R.id.edit_reset_one).performClick()
        assertEquals(ControlLayout.defaults().find("a"), saved().find("a"))
        assertEquals(ControlPreset.CLAW.spots.getValue("b").y, saved().find("b")!!.yFrac, 0.001f)
        activity.findViewById<Button>(R.id.edit_preset_default).performClick()
        assertEquals(ControlLayout.defaults().find("b")!!.yFrac, saved().find("b")!!.yFrac, 0.001f)
    }

    @Test
    fun withNothingPickedTheSlidersAreForEveryControl() {
        assertEquals(ControlLayout.UNSCALED, activity.findViewById<SeekBar>(R.id.edit_size).progress)
        assertTrue(activity.findViewById<SeekBar>(R.id.edit_opacity).isEnabled)
        activity.findViewById<Button>(R.id.edit_done).performClick()
        assertTrue(activity.isFinishing)
    }
}
