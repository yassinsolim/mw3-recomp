package com.mw2.recomp

import android.content.Context
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.hardware.display.DisplayManager
import android.os.Build
import android.os.Handler
import android.os.HandlerThread
import android.os.Process
import android.view.Display
import kotlin.math.max
import kotlin.math.sqrt

/**
 * The phone's gyroscope turning the view (GyroLook has the arithmetic): off
 * unless the player turns it on, and then added to whatever a finger or a
 * controller's stick does.
 *
 * The game rotation vector is read 200 times a second on a thread of its
 * own. The system delivers a sensor on the main thread unless told
 * otherwise, behind every touch and every frame of the app's own drawing;
 * 200 a second is the most an app is given without a permission, and at the
 * usual "game" rate of 50 a turn would reach the view up to a frame later
 * than it does.
 */
class GyroInput(context: Context) : SensorEventListener {

    private val sensors = context.getSystemService(Context.SENSOR_SERVICE) as SensorManager
    private val sensor: Sensor? = sensors.getDefaultSensor(Sensor.TYPE_GAME_ROTATION_VECTOR)
    // The display the game is on, whose rotation turns the picture: not the
    // default display when the game has been moved to a handheld's second
    // screen (the AYN Thor has two).
    private val display: Display? =
        (if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) runCatching { context.display }.getOrNull() else null)
            ?: (context.getSystemService(Context.DISPLAY_SERVICE) as DisplayManager).getDisplay(Display.DEFAULT_DISPLAY)

    private val look = GyroLook()
    private val turn = FloatArray(2)
    private var thread: HandlerThread? = null
    /** The gyro thread's, while listening: where a fed attitude (DebugGyro) is handled, as the sensor's own samples are. */
    @Volatile
    private var handler: Handler? = null
    private var rotation = 0
    private var rotationReadNanos = 0L

    /** Degrees the view turns for a degree the phone is turned. */
    @Volatile
    var sensitivity = 1f

    /** Which axes of the phone's turn are turned round: a finger's two switches and the gyroscope's own left and right, and up and down (LookInvert.forGyroscope). */
    @Volatile
    var invert: LookInvert = LookInvert.NONE

    /** Whether this phone has the sensor at all. */
    val available: Boolean
        get() = sensor != null

    /** Listens, or stops listening: nothing is read while the setting is off or the game is away. */
    fun listen(on: Boolean) {
        if (on == (thread != null) || sensor == null) return
        if (on) {
            val started = HandlerThread("gyro-look", Process.THREAD_PRIORITY_DISPLAY).apply { start() }
            thread = started
            val onThread = Handler(started.looper)
            handler = onThread
            sensors.registerListener(this, sensor, PERIOD_MICROS, onThread)
            live = this
        } else {
            sensors.unregisterListener(this)
            thread?.quitSafely()
            thread = null
            handler = null
            look.reset()
            if (live === this) live = null
        }
    }

    override fun onSensorChanged(event: SensorEvent) {
        val values = event.values
        if (values.size < 3) return
        // The screen turns with the phone between the two landscapes; asked
        // twice a second, not at every sample.
        if (event.timestamp - rotationReadNanos > 500_000_000L || rotationReadNanos == 0L) {
            rotation = display?.rotation ?: 0
            rotationReadNanos = event.timestamp
        }
        // Older sensors leave the fourth number out: it is what makes the
        // four a unit.
        val x = values[0]
        val y = values[1]
        val z = values[2]
        val w = if (values.size >= 4) values[3] else sqrt(max(0f, 1f - x * x - y * y - z * z))
        attitude(x, y, z, w, event.timestamp)
    }

    /** One attitude of the phone (as the sensor reports it, at [nanos]) turned into the view's turn, with the switches and the sensitivity. */
    private fun attitude(x: Float, y: Float, z: Float, w: Float, nanos: Long) {
        if (look.turn(x, y, z, w, nanos, rotation, turn)) {
            val flip = invert
            NativeBridge.nativeGyroDelta(
                flip.right(turn[0]) * sensitivity, flip.down(turn[1]) * sensitivity, System.nanoTime(),
            )
        }
    }

    /**
     * A debug build's way to turn the phone without a hand (DebugGyro): the attitude goes where the sensor's would,
     * through the display's rotation, the switches and the sensitivity, handled on the gyroscope's own thread (a sample
     * that is on its way there is handled first: GyroLook and the turn are that thread's alone). The sensor is not
     * asked, and not listened to from the first one on (its samples would fight the fed ones over the last attitude).
     * Nothing happens while the game is not listening.
     */
    internal fun feed(x: Float, y: Float, z: Float, w: Float, nanos: Long) {
        sensors.unregisterListener(this)
        handler?.post {
            rotation = display?.rotation ?: 0
            attitude(x, y, z, w, nanos)
        }
    }

    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) = Unit

    companion object {
        private const val PERIOD_MICROS = 5_000

        /** The one that is listening, for a debug build's DebugGyro; nothing of a release build reads it. */
        @Volatile
        internal var live: GyroInput? = null
    }
}
