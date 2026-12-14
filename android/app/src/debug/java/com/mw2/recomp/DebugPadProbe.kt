package com.mw2.recomp

import android.app.Activity
import android.os.Bundle
import android.util.Log
import android.view.InputDevice
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager

/**
 * A debug build's way to see what a controller comes to, with no game built: an empty screen that reads every motion
 * event of a controller as the game's GamepadInput does (PadAxes, PadReadings, PadReplay: the same code, kept for each
 * pad) and writes what the runtime would be told to the log, for checking a pad's layout with a virtual pad
 * (docs/android.md, "Which axes are the triggers and the right stick").
 *
 *     adb shell am start -n <package>/com.mw2.recomp.DebugPadProbe
 *     adb logcat -s PadProbe
 *
 * One line a motion event: the pad's id and name, how many reports the event carried, which pair of axes the pad has
 * been shown to have its triggers on ("none" while it is read as it always was), the right stick the newest report
 * says (what the game's right stick would be) and the two triggers as the runtime is told them, 0 to 255 (the calls
 * made for the event, as PadReplay makes them). Not in a release build: this is the debug source set's.
 */
class DebugPadProbe : Activity() {
    private val layouts = HashMap<Int, PadAxes>()
    private val triggers = HashMap<Int, PadTriggers>()
    private var count = 0

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        setContentView(View(this))
        Log.i(TAG, "listening: move a controller's sticks and triggers")
    }

    override fun onGenericMotionEvent(event: MotionEvent): Boolean {
        if (event.source and InputDevice.SOURCE_JOYSTICK != InputDevice.SOURCE_JOYSTICK ||
            event.action != MotionEvent.ACTION_MOVE
        ) {
            Log.i(TAG, "#${++count} not a pad's move: device ${event.deviceId} source 0x%x action ${event.action}".format(event.source))
            return super.onGenericMotionEvent(event)
        }
        val layout = layouts.getOrPut(event.deviceId) { PadAxes.of(event) }
        val held = triggers.getOrPut(event.deviceId) { PadTriggers() }
        val readings = PadReadings.of(event, layout)
        val calls = PadReplay.pushes(readings, held, 0)
        val newest = readings.last()
        // The event's own axes, as Android reports them (0 for one that has not reported yet), and a number: the
        // system's log joins lines that are the same, and a pad that rests sends many.
        Log.i(
            TAG,
            "#${++count} id ${event.deviceId} \"${event.device?.name}\" reports ${readings.size} " +
                "z %.2f rz %.2f rx %.2f ry %.2f | triggers on ${layout.triggersOn ?: "none"} | ".format(
                    event.getAxisValue(MotionEvent.AXIS_Z), event.getAxisValue(MotionEvent.AXIS_RZ),
                    event.getAxisValue(MotionEvent.AXIS_RX), event.getAxisValue(MotionEvent.AXIS_RY),
                ) + "right stick %.2f %.2f told lt %d rt %d (%d calls)".format(
                    newest.rx, newest.ry, calls.last().leftTrigger, calls.last().rightTrigger, calls.size,
                ),
        )
        return true
    }

    private companion object {
        const val TAG = "PadProbe"
    }
}
