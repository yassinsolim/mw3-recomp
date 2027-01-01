package com.mw2.recomp

import android.graphics.Color
import android.os.Build
import android.os.Bundle
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.FrameLayout
import androidx.core.view.ViewCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat

/**
 * Settings, Controls, Edit controls: the game's own pad and its editor
 * ([ControlEditor]) over the whole screen, without the game. It edits the same
 * file the game reads (ControlLayout), and a game left in the background reads
 * it again when it comes back (GameActivity).
 */
class TouchLayoutActivity : PadActivity() {
    private lateinit var overlay: TouchOverlayView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // The pad has the whole glass here as it has in the game: a place is a share of it.
        WindowCompat.setDecorFitsSystemWindows(window, false)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            window.attributes = window.attributes.apply {
                layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
            }
        }
        val root = FrameLayout(this).apply { setBackgroundColor(Color.rgb(28, 34, 40)) }
        overlay = TouchOverlayView(this).apply {
            layout = ControlLayout.load(this@TouchLayoutActivity)
            editing = true
            onLayoutEdited = ::save
        }
        root.addView(
            overlay,
            FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT),
        )
        setContentView(root)
        ViewCompat.setOnApplyWindowInsetsListener(root) { _, insets ->
            val cut = insets.getInsets(WindowInsetsCompat.Type.displayCutout())
            overlay.cutout = StatsPlace.Insets(cut.left, cut.top, cut.right, cut.bottom)
            insets
        }
        ControlEditor(this, root, overlay, ::save, ::finish).attach()
    }

    private fun save() = overlay.layout.save(this)

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (!hasFocus) return
        WindowInsetsControllerCompat(window, window.decorView).apply {
            hide(WindowInsetsCompat.Type.systemBars())
            systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }
    }

    override fun onPause() {
        super.onPause()
        save()
    }
}
