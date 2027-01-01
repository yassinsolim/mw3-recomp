package com.mw2.recomp

/**
 * In-game controller layout transforms applied right before the runtime receives
 * a controller's state ([GamepadInput.push]).
 *
 * - **Flipped bumpers and triggers** ([flipTriggers]): LB/RB drive LT/RT at full
 *   pull (`255`) for instant digital aim/fire, while pulling LT/RT past
 *   [TRIGGER_THRESHOLD] drives LB/RB (tactical/lethal equipment).
 * - **Tactical layout** ([tactical]): swaps `B` and `R3` (right-stick click) so
 *   crouch/prone/slide stays under the aiming thumb and melee moves to `B`.
 *
 * Both options compose cleanly with each other ("Tactical Flipped") and with
 * [PadButtonSwap] (Nintendo A/B & X/Y swap runs first on physical keys).
 */
object PadLayout {
    /** Pull threshold (`0..255`, ~25%) at which a flipped trigger counts as a bumper press. */
    const val TRIGGER_THRESHOLD = 64
    const val TRIGGER_FULL = 255

    internal fun apply(state: PadPush, flipTriggers: Boolean, tactical: Boolean): PadPush {
        if (!flipTriggers && !tactical) return state

        var buttons = state.buttons
        var leftTrigger = state.leftTrigger
        var rightTrigger = state.rightTrigger

        if (flipTriggers) {
            val hadLb = (buttons and NativeBridge.LB) != 0
            val hadRb = (buttons and NativeBridge.RB) != 0
            buttons = buttons and (NativeBridge.LB or NativeBridge.RB).inv()
            if (leftTrigger >= TRIGGER_THRESHOLD) buttons = buttons or NativeBridge.LB
            if (rightTrigger >= TRIGGER_THRESHOLD) buttons = buttons or NativeBridge.RB
            leftTrigger = if (hadLb) TRIGGER_FULL else 0
            rightTrigger = if (hadRb) TRIGGER_FULL else 0
        }

        if (tactical) {
            val hadB = (buttons and NativeBridge.B) != 0
            val hadR3 = (buttons and NativeBridge.R3) != 0
            buttons = buttons and (NativeBridge.B or NativeBridge.R3).inv()
            if (hadB) buttons = buttons or NativeBridge.R3
            if (hadR3) buttons = buttons or NativeBridge.B
        }

        return PadPush(buttons, leftTrigger, rightTrigger)
    }
}
