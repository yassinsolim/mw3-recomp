package com.mw2.recomp

import android.app.Activity
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.FrameLayout
import android.widget.SeekBar
import android.widget.TextView
import androidx.appcompat.widget.SwitchCompat
import kotlin.math.roundToInt

/**
 * The editor's own strip over the pad while it is edited, in the game
 * (GameActivity) and from Settings (TouchLayoutActivity). Everything on it
 * acts on whichever control is selected, and its two sliders on every control
 * while none is; dragging and pinching happen on the control itself
 * (TouchOverlayView). What it changes is saved as it is changed.
 */
class ControlEditor(
    private val activity: Activity,
    private val root: FrameLayout,
    private val overlay: TouchOverlayView,
    private val save: () -> Unit,
    private val done: () -> Unit,
) {
    private val view: View = activity.layoutInflater.inflate(R.layout.edit_panel, root, false)
    private val title: TextView = view.findViewById(R.id.edit_title)
    private val sizeRow: View = view.findViewById(R.id.edit_size_row)
    private val size: SeekBar = view.findViewById(R.id.edit_size)
    private val opacity: SeekBar = view.findViewById(R.id.edit_opacity)
    private val visible: SwitchCompat = view.findViewById(R.id.edit_visible)
    private val toggle: SwitchCompat = view.findViewById(R.id.edit_toggle)
    private val snap: SwitchCompat = view.findViewById(R.id.edit_snap)
    private val resetOne: Button = view.findViewById(R.id.edit_reset_one)
    private var current: ControlElement? = null
    private var attached = false
    private var atTop = false

    /** What the size slider for every control scales: the layout of the moment the selection was dropped. */
    private var unscaled: Map<String, ControlPreset.Spot> = emptyMap()

    init {
        size.max = 100
        opacity.max = 100
        size.setOnSeekBarChangeListener(Slider { value ->
            val element = current
            if (element == null) {
                overlay.layout.place(unscaled, ControlLayout.scaleAt(value))
            } else {
                element.sizeDp = ControlLayout.MIN_SIZE_DP +
                    (ControlLayout.MAX_SIZE_DP - ControlLayout.MIN_SIZE_DP) * (value / 100f)
            }
            overlay.keepOnScreen(element)
        })
        opacity.setOnSeekBarChangeListener(Slider { value ->
            val alpha = (value / 100f).coerceIn(ControlLayout.MIN_ALPHA, 1f)
            val element = current
            if (element == null) overlay.layout.fadeAll(alpha) else element.alpha = alpha
        })
        visible.setOnCheckedChangeListener { _, checked ->
            val element = current ?: return@setOnCheckedChangeListener
            element.visible = checked
            changed()
        }
        toggle.setOnCheckedChangeListener { _, checked ->
            val element = current ?: return@setOnCheckedChangeListener
            element.toggle = checked
            changed()
        }
        snap.setOnCheckedChangeListener { _, checked -> overlay.snapToGrid = checked }
        resetOne.setOnClickListener {
            val element = current ?: return@setOnClickListener
            overlay.layout.reset(element.id)
            overlay.select(overlay.layout.find(element.id))
            changed()
        }
        view.findViewById<Button>(R.id.edit_reset_all).setOnClickListener {
            PadScreens.dialog(activity)
                .setTitle(R.string.reset_all)
                .setMessage(R.string.reset_all_explained)
                .setNegativeButton(R.string.cancel, null)
                .setPositiveButton(R.string.reset) { _, _ ->
                    overlay.layout.resetAll()
                    overlay.select(null)
                    changed()
                }
                .show()
        }
        for ((id, preset) in listOf(
            R.id.edit_preset_default to ControlPreset.DEFAULT,
            R.id.edit_preset_compact to ControlPreset.COMPACT,
            R.id.edit_preset_claw to ControlPreset.CLAW,
        )) {
            view.findViewById<Button>(id).setOnClickListener {
                overlay.layout.place(preset.spots)
                overlay.keepOnScreen(null)
                overlay.select(null)
                changed()
            }
        }
        view.findViewById<Button>(R.id.edit_move_panel).setOnClickListener {
            atTop = !atTop
            view.layoutParams = place()
        }
        view.findViewById<Button>(R.id.edit_done).setOnClickListener { done() }
    }

    /** A slider's moves by the player; what it leaves is saved when the finger lifts, and by [done] for a pad's steps. */
    private inner class Slider(private val moved: (Int) -> Unit) : SeekBar.OnSeekBarChangeListener {
        override fun onProgressChanged(bar: SeekBar, value: Int, fromUser: Boolean) {
            if (!fromUser) return
            moved(value)
            overlay.refresh()
        }

        override fun onStartTrackingTouch(bar: SeekBar) = Unit
        override fun onStopTrackingTouch(bar: SeekBar) = save()
    }

    private fun changed() {
        overlay.refresh()
        save()
    }

    /** Along the bottom, or along the top for the controls the strip covers there. */
    private fun place() = FrameLayout.LayoutParams(
        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT,
        if (atTop) Gravity.TOP else Gravity.BOTTOM,
    )

    fun attach() {
        if (attached) return
        overlay.onSelectionChanged = ::show
        // Out of the way while a control is dragged, which may be to under it.
        overlay.onDragging = { view.visibility = if (it) View.INVISIBLE else View.VISIBLE }
        view.visibility = View.VISIBLE
        root.addView(view, place())
        attached = true
        show(null)
    }

    fun detach() {
        if (!attached) return
        overlay.onSelectionChanged = null
        overlay.onDragging = null
        root.removeView(view)
        attached = false
    }

    private fun show(element: ControlElement?) {
        current = element
        visible.isEnabled = element != null
        resetOne.isEnabled = element != null
        toggle.isEnabled = element?.kind == ControlKind.BUTTON || element?.kind == ControlKind.TRIGGER
        if (element == null) {
            title.text = activity.getString(R.string.edit_pick_one) + " " + activity.getString(R.string.edit_all)
            sizeRow.visibility = View.VISIBLE
            unscaled = overlay.layout.spots()
            size.progress = ControlLayout.UNSCALED
            opacity.progress = (overlay.layout.meanAlpha() * 100f).roundToInt()
            return
        }
        // The look area has no size or opacity: it can be moved to the
        // other half, or switched off.
        val drawn = element.adjustable
        title.text = activity.getString(if (drawn) R.string.edit_selected else R.string.edit_selected_fixed, element.label)
        sizeRow.visibility = if (drawn) View.VISIBLE else View.GONE
        size.progress = (
            (element.sizeDp - ControlLayout.MIN_SIZE_DP) /
                (ControlLayout.MAX_SIZE_DP - ControlLayout.MIN_SIZE_DP) * 100f
            ).roundToInt().coerceIn(0, 100)
        opacity.progress = (element.alpha * 100f).roundToInt().coerceIn(0, 100)
        visible.isChecked = element.visible
        toggle.isChecked = element.toggle
    }
}
