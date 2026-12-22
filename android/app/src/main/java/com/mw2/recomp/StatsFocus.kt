package com.mw2.recomp

import android.view.View
import android.view.ViewGroup

/**
 * The key focus of the performance counter and its card (GameActivity's
 * hudContainer holds both).
 *
 * Closed, the counter is for a finger: its container blocks the focus, so
 * a key from a device the game did not take as a controller cannot land on
 * the pill and open the card over the game. Open, the card's Close and
 * Console have to be reachable by such keys, or the card can be opened and
 * never closed without a touch: the block is lifted and the focus is put
 * on Close.
 */
object StatsFocus {

    /** ViewGroup's descendant focusability for the counter's container. */
    fun descendants(open: Boolean): Int =
        if (open) ViewGroup.FOCUS_AFTER_DESCENDANTS else ViewGroup.FOCUS_BLOCK_DESCENDANTS

    /**
     * Call after the card is shown and before it is hidden: Close takes the
     * focus only while it can be seen, and the focus that leaves a hidden
     * Close must find the container blocked already, or it lands on the pill.
     *
     * A card opened by a tap is opened in touch mode, where Close cannot
     * hold the focus. It is the default focus instead: the first arrow key
     * after the tap ends touch mode and Android puts the focus there.
     */
    fun apply(container: ViewGroup, close: View, open: Boolean) {
        container.descendantFocusability = descendants(open)
        close.isFocusedByDefault = open
        if (open) close.requestFocus()
    }
}
