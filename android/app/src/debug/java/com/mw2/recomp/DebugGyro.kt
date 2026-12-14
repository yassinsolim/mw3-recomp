package com.mw2.recomp

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.util.Log

/**
 * A debug build's way to turn the phone without a hand, for checking that a finger and the gyroscope look the same
 * way in a game and that each Invert switch turns what it says (docs/android.md, "Gyroscope and finger, up and down").
 *
 *     adb shell am broadcast -n <package>/com.mw2.recomp.DebugGyro --ef x 0 --ef y 0 --ef z 0 --ef w 1
 *
 * hands the game's gyroscope one attitude of the phone as the game rotation vector reports it (the quaternion that
 * takes the phone's axes to the world's), where the sensor's own samples would go: through GyroLook, the display's
 * rotation, Invert and the gyroscope's own switches, and the sensitivity. Two attitudes a few milliseconds apart are
 * a turn. Nothing happens while the game is not listening to the gyroscope (Gyroscope aiming off, or the game away).
 * Not in a release build: this is the debug source set's.
 */
class DebugGyro : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        val gyro = GyroInput.live
        if (gyro == null) {
            Log.w("DebugGyro", "no gyroscope is listening: turn Gyroscope aiming on and start the game")
            return
        }
        val nanos = intent.getLongExtra("nanos", System.nanoTime())
        gyro.feed(
            intent.getFloatExtra("x", 0f), intent.getFloatExtra("y", 0f), intent.getFloatExtra("z", 0f),
            intent.getFloatExtra("w", 1f), nanos,
        )
        Log.i("DebugGyro", "attitude fed at $nanos")
    }
}
