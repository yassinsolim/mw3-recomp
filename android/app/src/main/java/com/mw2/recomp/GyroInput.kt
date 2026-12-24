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
 *
 * The gyroscope and the accelerometer are read beside it, on the same
 * thread, only to learn the gyroscope's constant error while the phone lies
 * still (GyroBias): the rotation vector turns with that error about the
 * vertical, and on a phone whose system does not take it out (the Retroid
 * Pocket Flip 2) the view turned by itself. What is learnt is kept for the
 * next session, in a file of its own; it is not a setting.
 */
class GyroInput(context: Context) : SensorEventListener {

    private val sensors = context.getSystemService(Context.SENSOR_SERVICE) as SensorManager
    private val sensor: Sensor? = sensors.getDefaultSensor(Sensor.TYPE_GAME_ROTATION_VECTOR)
    // The system's calibrated gyroscope, not the uncalibrated one: whatever error the system takes out is not learnt again.
    private val gyroscope: Sensor? = sensors.getDefaultSensor(Sensor.TYPE_GYROSCOPE)
    private val accelerometer: Sensor? = sensors.getDefaultSensor(Sensor.TYPE_ACCELEROMETER)
    private val stored = context.applicationContext.getSharedPreferences(BIAS_FILE, Context.MODE_PRIVATE)
    private val bias = GyroBias()
    private val correction = FloatArray(3)
    // The display the game is on, whose rotation turns the picture: not the
    // default display when the game has been moved to a handheld's second
    // screen (the AYN Thor has two).
    private val display: Display? =
        (if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) runCatching { context.display }.getOrNull() else null)
            ?: (context.getSystemService(Context.DISPLAY_SERVICE) as DisplayManager).getDisplay(Display.DEFAULT_DISPLAY)

    private val look = GyroLook()

    init {
        val name = gyroscope?.name
        if (name != null && stored.getString(KEY_SENSOR, null) == name) {
            bias.restore(
                stored.getFloat(KEY_X, 0f), stored.getFloat(KEY_Y, 0f), stored.getFloat(KEY_Z, 0f),
                stored.getFloat(KEY_FOLLOWS, 0f), stored.getFloat(KEY_SECONDS, 0f),
            )
        }
    }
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
            if (gyroscope != null && accelerometer != null) {
                sensors.registerListener(this, gyroscope, PERIOD_MICROS, onThread)
                sensors.registerListener(this, accelerometer, ACCEL_PERIOD_MICROS, onThread)
            }
            live = this
        } else {
            sensors.unregisterListener(this)
            val stopped = thread
            thread = null
            handler = null
            // What the thread learnt, once it has handled what it was handed.
            if (stopped != null) {
                Handler(stopped.looper).post { save() }
                stopped.quitSafely()
            }
            look.reset()
            if (live === this) live = null
        }
    }

    override fun onSensorChanged(event: SensorEvent) {
        val values = event.values
        if (values.size < 3) return
        when (event.sensor.type) {
            Sensor.TYPE_GYROSCOPE -> return bias.gyro(values[0], values[1], values[2], event.timestamp)
            Sensor.TYPE_ACCELEROMETER -> return bias.accel(values[0], values[1], values[2], event.timestamp)
        }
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
        bias.correction(correction)
        val turned = look.turn(x, y, z, w, nanos, rotation, turn, correction)
        if (!look.vertical.isNaN()) bias.vertical(look.vertical, look.verticalSeconds, nanos)
        if (turned) {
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
            bias.pause()
            rotation = display?.rotation ?: 0
            attitude(x, y, z, w, nanos)
        }
    }

    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) = Unit

    /** Keeps what was learnt for the next session (on the gyroscope's thread, as it was learnt). */
    private fun save() {
        // A new gyro thread may already be feeding the same GyroBias (paused and resumed at once): it locks itself.
        bias.pause()
        val name = gyroscope?.name ?: return
        val learnt = bias.snapshot() ?: return
        stored.edit()
            .putString(KEY_SENSOR, name)
            .putFloat(KEY_X, learnt[0]).putFloat(KEY_Y, learnt[1]).putFloat(KEY_Z, learnt[2])
            .putFloat(KEY_FOLLOWS, learnt[3]).putFloat(KEY_SECONDS, learnt[4])
            .apply()
    }

    companion object {
        private const val PERIOD_MICROS = 5_000
        private const val ACCEL_PERIOD_MICROS = 20_000
        private const val BIAS_FILE = "gyro_bias"
        private const val KEY_SENSOR = "sensor"
        private const val KEY_X = "x"
        private const val KEY_Y = "y"
        private const val KEY_Z = "z"
        private const val KEY_FOLLOWS = "follows"
        private const val KEY_SECONDS = "seconds"

        /** The one that is listening, for a debug build's DebugGyro; nothing of a release build reads it. */
        @Volatile
        internal var live: GyroInput? = null
    }
}
