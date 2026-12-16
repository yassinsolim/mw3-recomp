package com.mw2.recomp

/**
 * What one controller holds as the game is told of it: its buttons (the
 * bits of [NativeBridge]), its sticks and its triggers. [GamepadInput] keeps
 * one for each player.
 *
 * Two ways to let go, for two reasons. The pad is gone, or its events are
 * the app's menu's from now on, and the game would never see anything come
 * up: [releaseAll]. A setting changed what a button is called (the swap of A
 * with B and of X with Y): a button held under its old name must not stay
 * held, but a stick or a trigger is the same under both and still where the
 * player has it, and Android reports a stick only when it moves, so a
 * stick zeroed here would stay zero for as long as the thumb stayed on it:
 * [releaseButtons]. The D-pad is the same under both names too, and a pad
 * that sends it as a hat sends it as an axis, which Android reports only
 * when it changes: a hat bit cleared here would stay clear until the thumb
 * let go and pressed again, so it is kept like the sticks.
 */
class PadHeld {
    /** The bits of the buttons that are down. */
    var buttons = 0

    /** Left stick x and y, right stick x and y, each -1 to 1 and pointing up as the guest's do. */
    val axes = FloatArray(4)

    val triggers = PadTriggers()

    /** Every button, stick and trigger let go. */
    fun releaseAll() {
        buttons = 0
        axes.fill(0f)
        triggers.release()
    }

    /**
     * The buttons let go but the D-pad (up, down, left, right); the sticks and the triggers stay as they are.
     * The A, B, X and Y that are swapped are among the buttons let go; the D-pad is not renamed by the swap.
     */
    fun releaseButtons() {
        buttons = buttons and PadReplay.DPAD
    }
}
