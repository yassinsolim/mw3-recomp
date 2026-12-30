package com.mw2.recomp

import android.app.Activity
import android.content.Context
import android.os.SystemClock
import android.view.MotionEvent
import java.util.concurrent.TimeUnit
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import org.robolectric.annotation.Implementation
import org.robolectric.annotation.Implements
import org.robolectric.shadows.ShadowLooper

/** The runtime's side of the pad, which here only keeps what it is told. */
@Implements(NativeBridge::class)
class PadRecorder {
    @Implementation
    fun isLoaded(): Boolean = true

    @Implementation
    fun nativeTouchState(
        buttons: Int, leftTrigger: Int, rightTrigger: Int, leftX: Float, leftY: Float, rightX: Float, rightY: Float,
    ) {
        sprint = buttons and NativeBridge.L3 != 0
        rightTriggers += rightTrigger
    }

    @Implementation
    fun nativeLookDelta(dx: Float, dy: Float, eventNanos: Long) {
        lookX += dx
    }

    companion object {
        var sprint = false
        val rightTriggers = mutableListOf<Int>()
        var lookX = 0f
    }
}

/**
 * Fingers on the on-screen pad, and the pad's state the game is sent for them:
 * Fire is the right trigger pulled all the way for as long as its finger is
 * down, whatever that finger and the others do, and auto-sprint presses the
 * left stick's click for a stick held forward and for no other.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], shadows = [PadRecorder::class], instrumentedPackages = ["com.mw2.recomp"])
class TouchPadStateTest {
    private val context: Context get() = RuntimeEnvironment.getApplication()
    private lateinit var view: TouchOverlayView
    private val down = linkedMapOf<Int, Pair<Float, Float>>()

    @Before
    fun aPadOnAScreen() {
        SettingsFile.of(context).edit().clear().commit()
        // On a window: a view on none keeps what it posts for later, and auto-sprint waits for its delay so.
        val activity = Robolectric.buildActivity(Activity::class.java).setup().get()
        view = TouchOverlayView(activity)
        activity.setContentView(view)
        ShadowLooper.idleMainLooper()
        view.layout(0, 0, WIDTH, HEIGHT)
        PadRecorder.sprint = false
        PadRecorder.rightTriggers.clear()
        PadRecorder.lookX = 0f
    }

    private fun send(action: Int, finger: Int) {
        val ids = down.keys.toList()
        val properties = ids.map { MotionEvent.PointerProperties().apply { id = it } }.toTypedArray()
        val places = ids.map { MotionEvent.PointerCoords().apply { x = down[it]!!.first; y = down[it]!!.second } }.toTypedArray()
        val now = SystemClock.uptimeMillis()
        val masked = action or (ids.indexOf(finger) shl MotionEvent.ACTION_POINTER_INDEX_SHIFT)
        val event = MotionEvent.obtain(now, now, masked, ids.size, properties, places, 0, 0, 1f, 1f, 0, 0, 0, 0)
        view.onTouchEvent(event)
        event.recycle()
    }

    private fun press(finger: Int, x: Float, y: Float) {
        down[finger] = x to y
        send(if (down.size == 1) MotionEvent.ACTION_DOWN else MotionEvent.ACTION_POINTER_DOWN, finger)
    }

    private fun move(finger: Int, x: Float, y: Float) {
        down[finger] = x to y
        send(MotionEvent.ACTION_MOVE, down.keys.first())
    }

    private fun lift(finger: Int) {
        send(if (down.size == 1) MotionEvent.ACTION_UP else MotionEvent.ACTION_POINTER_UP, finger)
        down.remove(finger)
    }

    private fun centre(id: String): Pair<Float, Float> =
        view.layout.find(id)!!.let { it.xFrac * WIDTH to it.yFrac * HEIGHT }

    private val fire: String get() =
        view.layout.elements.first { it.kind == ControlKind.TRIGGER && it.value == 1 && it.visible }.id

    @Test
    fun fireIsAFullPullUntilItsOwnFingerIsUp() {
        val (x, y) = centre(fire)
        press(0, x, y)
        assertEquals(255, PadRecorder.rightTriggers.last())
        // Dragged off the button to turn the view, as a player who fires and aims with one thumb does.
        for (step in 1..10) move(0, x - 40f * step, y)
        assertTrue("the view turned", PadRecorder.lookX != 0f)
        // Another finger turns the view and comes up, and the movement stick is used.
        press(1, WIDTH * 0.6f, HEIGHT * 0.4f)
        move(1, WIDTH * 0.55f, HEIGHT * 0.4f)
        lift(1)
        val (stickX, stickY) = centre("stick")
        press(2, stickX, stickY)
        lift(2)
        assertEquals("never let go nor weaker", setOf(255), PadRecorder.rightTriggers.toSet())
        lift(0)
        assertEquals(0, PadRecorder.rightTriggers.last())
    }

    private fun sprintsPushed(dx: Float, dy: Float): Boolean {
        val (x, y) = centre("stick")
        press(0, x, y)
        move(0, x + dx, y + dy)
        assertFalse("not before the delay", PadRecorder.sprint)
        ShadowLooper.idleMainLooper(AutoSprint.DEFAULT_DELAY_MILLIS + 50, TimeUnit.MILLISECONDS)
        val sprinted = PadRecorder.sprint
        lift(0)
        assertFalse("let go with the finger", PadRecorder.sprint)
        return sprinted
    }

    @Test
    fun autoSprintIsForAStickHeldForward() {
        assertFalse("off in a new install", sprintsPushed(0f, -FAR))
        Prefs(context).autoSprint = true
        assertTrue("forward", sprintsPushed(0f, -FAR))
        assertFalse("backward", sprintsPushed(0f, FAR))
        assertFalse("left", sprintsPushed(-FAR, 0f))
        assertFalse("right", sprintsPushed(FAR, 0f))
        assertFalse("forward and right", sprintsPushed(FAR, -FAR))
    }

    @Test
    fun autoSprintIsKeptForAnotherReaderOfTheSettings() {
        assertFalse(Prefs(context).autoSprint)
        Prefs(context).autoSprint = true
        assertTrue(Prefs(context).autoSprint)
        Prefs(context).autoSprint = false
        assertFalse(Prefs(context).autoSprint)
    }

    private companion object {
        const val WIDTH = 1920
        const val HEIGHT = 1080
        const val FAR = 400f
    }
}
