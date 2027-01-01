package com.mw2.recomp

import android.os.Build
import android.os.CombinedVibration
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.view.InputDevice
import androidx.annotation.RequiresApi

/** Something that vibrates: the phone, or a controller. */
internal interface RumbleOutput {
    /** Whether the title's heavy and light motors are two here, or one at the faster speed. */
    val twoMotors: Boolean

    /** One vibration at amplitudes of 0 to 255, at least one of them above 0, in place of the one running. */
    fun start(low: Int, high: Int, millis: Long)

    fun cancel()
}

/**
 * Where the title's rumble is felt: in the controller player 1 is playing
 * with when it has motors of its own, else in the phone.
 *
 * Until 1 January 2027 it was always the phone, so a player with a Bluetooth
 * pad in hand heard the phone buzz on the table. The pad is the one last
 * used, not one that is merely connected: a press or a stick off its centre
 * makes it that ([padUsed]), and a finger on the game's screen makes it the
 * phone again ([touched]). A pad without a vibrator Android knows of is
 * played with the phone's, which is how every handheld's built-in pad that
 * was looked at is (the Retroid Pocket Flip 2's lists none, and the
 * handheld's own motor is the system's). A pad that goes takes its rumble
 * with it ([padGone]): the phone has it until another pad is used, and a pad
 * that comes back is a new device to Android and is asked again.
 *
 * What runs on the one is cancelled as the other takes over, and a speed the
 * title is holding goes on there. All on the main thread; [motorsOf] is
 * asked once for a pad, on its first press.
 */
internal class RumbleRoute(
    private val phone: RumbleOutput?,
    private val motorsOf: (deviceId: Int) -> RumbleOutput?,
) {
    private val motor = RumbleMotor()
    private val pads = HashMap<Int, RumbleOutput?>()
    private var padInUse: Int? = null

    /** What vibrates now; null for a phone without a vibrator. */
    var output: RumbleOutput? = phone
        private set

    /** Player 1's pad sent a press or a moved stick. True when the rumble is somewhere else from now on. */
    fun padUsed(deviceId: Int): Boolean {
        if (deviceId == padInUse) return false
        padInUse = deviceId
        if (deviceId !in pads) pads[deviceId] = motorsOf(deviceId)
        return moveTo(pads[deviceId] ?: phone)
    }

    /** A finger on the game's screen, or the controllers switched off. */
    fun touched(): Boolean {
        padInUse = null
        return moveTo(phone)
    }

    /** The pad is not there any more, or is another device under its id. */
    fun padGone(deviceId: Int): Boolean {
        pads.remove(deviceId)
        return if (deviceId == padInUse) touched() else false
    }

    private fun moveTo(next: RumbleOutput?): Boolean {
        if (next === output) return false
        output?.cancel()
        output = next
        motor.moveTo(next?.twoMotors == true)
        return true
    }

    /** The title's speeds at [now], 0..65535. */
    fun set(now: Long, lowFrequency: Int, highFrequency: Int) = motor.set(now, lowFrequency, highFrequency)

    /** Does what is due at [now], and says when to call again ([RumbleMotor.NOT_YET] for not before the next change). */
    fun drive(now: Long): Long {
        val to = output ?: return RumbleMotor.NOT_YET
        when (motor.poll(now)) {
            RumbleMotor.NOTHING -> {}
            RumbleMotor.CANCEL -> to.cancel()
            else -> to.start(motor.low, motor.high, RumbleMotor.ONE_SHOT_MILLIS)
        }
        return motor.nextAt()
    }

    /** Everything still at once: the game goes to the background. */
    fun stop() {
        motor.reset()
        output?.cancel()
    }

    companion object {
        /**
         * The amplitude for each of a controller's vibrators, by its id. For a
         * pad with two Android numbers the strong (low-frequency) motor 0 and
         * the weak one 1, in the kernel's own order; one alone has the faster
         * speed. A motor at rest is left out, as an effect of amplitude 0 is
         * refused.
         */
        fun amplitudes(ids: List<Int>, low: Int, high: Int): List<Pair<Int, Int>> {
            val sorted = ids.sorted()
            val asked = when (sorted.size) {
                0 -> emptyList()
                1 -> listOf(sorted[0] to maxOf(low, high))
                else -> listOf(sorted[0] to low, sorted[1] to high)
            }
            return asked.filter { it.second > 0 }
        }
    }
}

/** The phone's own vibrator, or a handheld's. */
internal class PhoneVibrator(private val vibrator: Vibrator) : RumbleOutput {
    override val twoMotors = false

    // A phone that refuses to vibrate is not a reason to stop playing.
    override fun start(low: Int, high: Int, millis: Long) {
        try { vibrator.vibrate(VibrationEffect.createOneShot(millis, maxOf(low, high))) } catch (_: Throwable) {}
    }

    override fun cancel() {
        try { vibrator.cancel() } catch (_: Throwable) {}
    }
}

/** A controller's motors, which Android hands to an app from version 12. */
@RequiresApi(Build.VERSION_CODES.S)
private class PadVibrators(
    private val manager: VibratorManager,
    private val ids: List<Int>,
) : RumbleOutput {
    override val twoMotors = ids.size > 1

    // Nor is a pad that went a moment ago.
    override fun start(low: Int, high: Int, millis: Long) {
        try {
            val together = CombinedVibration.startParallel()
            for ((id, amplitude) in RumbleRoute.amplitudes(ids, low, high)) {
                together.addVibrator(id, VibrationEffect.createOneShot(millis, amplitude))
            }
            manager.vibrate(together.combine())
        } catch (_: Throwable) {}
    }

    override fun cancel() {
        try { manager.cancel() } catch (_: Throwable) {}
    }
}

/** The motors of the controller [deviceId]; null where it has none, or Android is older than 12. */
internal fun padVibrators(deviceId: Int): RumbleOutput? {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) return null
    return try {
        val manager = InputDevice.getDevice(deviceId)?.vibratorManager ?: return null
        val ids = manager.vibratorIds.filter { manager.getVibrator(it).hasVibrator() }
        if (ids.isEmpty()) null else PadVibrators(manager, ids)
    } catch (_: Throwable) {
        null
    }
}
