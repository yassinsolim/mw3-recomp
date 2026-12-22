package com.mw2.recomp

import android.app.Activity
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotSame
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowLooper

/**
 * The key focus of the performance counter: off the closed pill (left from the Menu button does not
 * land on it), on the open card's Close, from there to Console, and off again once the card is closed.
 * The views are the game screen's in small: the counter's container first, the Menu button after it.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class StatsFocusTest {

    private class Screen {
        val activity: Activity = Robolectric.buildActivity(Activity::class.java).setup().get()
        val root = FrameLayout(activity)
        val container = FrameLayout(activity)
        val pill = TextView(activity).apply { text = "60 fps"; setOnClickListener { } }
        val console = TextView(activity).apply { text = "Console"; setOnClickListener { } }
        val close = TextView(activity).apply { text = "Close"; setOnClickListener { } }
        val card = LinearLayout(activity).apply {
            orientation = LinearLayout.HORIZONTAL
            visibility = View.GONE
            isFocusable = false
            addView(console, LinearLayout.LayoutParams(200, 60))
            addView(close, LinearLayout.LayoutParams(200, 60))
        }
        val menu = Button(activity).apply { text = "Menu" }

        init {
            container.descendantFocusability = StatsFocus.descendants(open = false)
            container.addView(pill, FrameLayout.LayoutParams(200, 60, Gravity.TOP or Gravity.START))
            container.addView(card, FrameLayout.LayoutParams(400, 60, Gravity.TOP or Gravity.START))
            root.addView(container, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
            root.addView(menu, FrameLayout.LayoutParams(200, 60, Gravity.TOP or Gravity.END))
            activity.setContentView(root, ViewGroup.LayoutParams(1280, 720))
            settle()
        }

        fun settle() {
            ShadowLooper.idleMainLooper()
            root.measure(
                View.MeasureSpec.makeMeasureSpec(1280, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(720, View.MeasureSpec.EXACTLY),
            )
            root.layout(0, 0, 1280, 720)
        }

        /** As GameActivity.setStatsExpanded does it. */
        fun setOpen(open: Boolean) {
            if (!open) StatsFocus.apply(container, close, open = false)
            card.visibility = if (open) View.VISIBLE else View.GONE
            pill.visibility = if (open) View.GONE else View.VISIBLE
            if (open) StatsFocus.apply(container, close, open = true)
            settle()
        }

        /** Keys are in use: a view that is not focusable by touch can hold the focus. */
        fun keysInUse() {
            activity.window.setLocalFocus(true, false)
            ShadowLooper.idleMainLooper()
        }
    }

    @Test
    fun theClosedCountersContainerBlocksTheFocusAndTheOpenCardsDoesNot() {
        assertEquals(ViewGroup.FOCUS_BLOCK_DESCENDANTS, StatsFocus.descendants(open = false))
        assertEquals(ViewGroup.FOCUS_AFTER_DESCENDANTS, StatsFocus.descendants(open = true))
    }

    @Test
    fun leftFromTheMenuButtonDoesNotLandOnTheClosedCounter() {
        val screen = Screen()
        screen.keysInUse()
        assertTrue(screen.menu.requestFocus())
        // The pill would be the nearest view to the left if it could take the focus.
        assertTrue(screen.pill.isFocusable)
        val next = screen.menu.focusSearch(View.FOCUS_LEFT)
        assertNotSame(screen.pill, next)
        assertFalse(screen.pill.requestFocus())
        assertSame(screen.menu, screen.root.findFocus())
    }

    @Test
    fun theOpenCardPutsTheFocusOnCloseAndKeysReachConsole() {
        val screen = Screen()
        screen.keysInUse()
        assertTrue(screen.menu.requestFocus())
        screen.setOpen(true)
        assertSame(screen.close, screen.root.findFocus())
        assertSame(screen.console, screen.close.focusSearch(View.FOCUS_LEFT))
        assertTrue(screen.console.requestFocus())
        assertSame(screen.close, screen.console.focusSearch(View.FOCUS_RIGHT))
        // The card itself takes no focus: nothing would show it there.
        assertFalse(screen.card.isFocusable)
    }

    @Test
    fun aCardOpenedByATapHasCloseAsTheFocusTheFirstKeyGives() {
        val screen = Screen()
        // Touch mode, as after the tap that opened the card: Close cannot take the focus yet.
        screen.activity.window.setLocalFocus(true, true)
        screen.setOpen(true)
        assertTrue(screen.close.isFocusedByDefault)
        // The first arrow key takes the window out of touch mode, and Android then gives the focus
        // to the view that is the default one (ViewRootImpl.leaveTouchMode).
        screen.keysInUse()
        assertSame(screen.close, screen.root.findFocus())
    }

    @Test
    fun closingTheCardTakesTheFocusOffItAndBlocksTheCounterAgain() {
        val screen = Screen()
        screen.keysInUse()
        screen.setOpen(true)
        assertSame(screen.close, screen.root.findFocus())
        screen.setOpen(false)
        assertEquals(ViewGroup.FOCUS_BLOCK_DESCENDANTS, screen.container.descendantFocusability)
        assertFalse(screen.close.isFocusedByDefault)
        assertFalse(screen.container.hasFocus())
        assertFalse(screen.pill.requestFocus())
        // The default focus is not the hidden Close any more: the first key after a tap finds the Menu button.
        assertTrue(screen.root.restoreDefaultFocus())
        assertSame(screen.menu, screen.root.findFocus())
        assertTrue(screen.menu.requestFocus())
        assertNotSame(screen.pill, screen.menu.focusSearch(View.FOCUS_LEFT))
    }
}
