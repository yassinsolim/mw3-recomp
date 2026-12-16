package com.mw2.recomp

import android.content.Context
import android.view.View.MeasureSpec
import android.widget.LinearLayout
import kotlin.math.min

/**
 * A LinearLayout that never grows past [maxHeightPx], however much its children ask for: a child that
 * wraps its content (a ScrollView) is measured into what is left, so that the open performance card
 * ends on the glass and its text scrolls. 0 means no bound. The bound itself is worked out in
 * StatsPlace.frame (cardMaxHeightPx).
 */
class BoundedHeightLinearLayout(context: Context) : LinearLayout(context) {

    var maxHeightPx: Int = 0
        set(value) {
            if (field != value) {
                field = value
                requestLayout()
            }
        }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val mode = MeasureSpec.getMode(heightMeasureSpec)
        if (maxHeightPx <= 0 || mode == MeasureSpec.EXACTLY) {
            super.onMeasure(widthMeasureSpec, heightMeasureSpec)
            return
        }
        // An exact height is the parent's decision; anything else is cut down to the bound.
        val size = if (mode == MeasureSpec.UNSPECIFIED) maxHeightPx else min(MeasureSpec.getSize(heightMeasureSpec), maxHeightPx)
        super.onMeasure(widthMeasureSpec, MeasureSpec.makeMeasureSpec(size, MeasureSpec.AT_MOST))
    }
}
