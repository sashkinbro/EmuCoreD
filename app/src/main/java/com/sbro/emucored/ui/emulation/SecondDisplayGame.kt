// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.ui.emulation

import android.app.Activity
import android.app.Presentation
import android.content.Context
import android.graphics.Color
import android.util.Log
import android.view.Display
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.SurfaceView
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.FrameLayout
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.LocalContext
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import kotlinx.coroutines.delay

private const val TAG = "SecondDisplayGame"

/**
 * Holds the game's one [SurfaceView] inside the AndroidView, so the surface itself can move to the
 * second display and back while Compose keeps its own parent view in place.
 */
internal class GameplaySurfaceHost(context: Context, val surface: SurfaceView) : FrameLayout(context) {
    init {
        addView(surface, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT))
    }
}

/** A plain window on the second display that keeps keys going to the game's activity. */
private class GameDisplayWindow(private val host: Activity, display: Display) : Presentation(host, display) {
    init {
        setCancelable(false)
        window?.apply {
            addFlags(
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or
                    WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON or
                    WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED
            )
            clearFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND)
            WindowCompat.setDecorFitsSystemWindows(this, false)
        }
    }

    fun tryShow(): Boolean = try {
        show()
        window?.let {
            it.setLayout(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT)
            WindowCompat.getInsetsController(it, it.decorView).hide(WindowInsetsCompat.Type.systemBars())
        }
        true
    } catch (error: RuntimeException) {
        Log.w(TAG, "Unable to open display ${display.displayId}", error)
        false
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean = host.dispatchKeyEvent(event)

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean = host.dispatchGenericMotionEvent(event)
}

/**
 * Shows the game picture on [display]: the game's surface leaves the main screen for a window on the
 * second display, and comes back when this leaves the composition, the app stops or the display goes.
 * [onEnded] is called when the move could not be made or the window closed on its own.
 */
@Composable
internal fun GameOnSecondDisplayHost(
    display: Display,
    surfaceHost: GameplaySurfaceHost,
    onEnded: () -> Unit
) {
    val context = LocalContext.current
    val activity = remember(context) { context.findHostActivity() }
    val owner = LocalLifecycleOwner.current
    val ended by rememberUpdatedState(onEnded)
    var started by remember(owner) { mutableStateOf(owner.lifecycle.currentState.isAtLeast(Lifecycle.State.STARTED)) }
    DisposableEffect(owner) {
        val observer = LifecycleEventObserver { _, _ ->
            started = owner.lifecycle.currentState.isAtLeast(Lifecycle.State.STARTED)
        }
        owner.lifecycle.addObserver(observer)
        onDispose { owner.lifecycle.removeObserver(observer) }
    }

    DisposableEffect(activity, display.displayId, surfaceHost, owner) {
        if (activity == null) {
            ended()
            return@DisposableEffect onDispose { }
        }
        val surface = surfaceHost.surface
        var window: GameDisplayWindow? = null

        fun restoreHome() {
            if (surface.parent === surfaceHost) return
            (surface.parent as? ViewGroup)?.removeView(surface)
            surfaceHost.addView(surface, FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT
            ))
            // Compose does not re-measure the unchanged host, so the surface would keep the second
            // display's size and sit in a corner: lay it out over the host right away.
            fun fitHome() {
                if (surface.parent !== surfaceHost || surfaceHost.width == 0 || surfaceHost.height == 0) return
                surface.measure(
                    View.MeasureSpec.makeMeasureSpec(surfaceHost.width, View.MeasureSpec.EXACTLY),
                    View.MeasureSpec.makeMeasureSpec(surfaceHost.height, View.MeasureSpec.EXACTLY)
                )
                surface.layout(0, 0, surfaceHost.width, surfaceHost.height)
            }
            fitHome()
            surfaceHost.post { fitHome() }
        }

        fun show() {
            if (window != null || !surfaceHost.isAttachedToWindow || !display.isValid || activity.isFinishing) return
            val created = GameDisplayWindow(activity, display)
            val target = FrameLayout(created.context).apply { setBackgroundColor(Color.BLACK) }
            created.setContentView(target)
            if (created.tryShow()) {
                created.setOnDismissListener {
                    if (window === created) {
                        window = null
                        restoreHome()
                        ended()
                    }
                }
                window = created
                surfaceHost.removeView(surface)
                target.addView(surface, FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT
                ))
            } else {
                val _ = runCatching { created.dismiss() }
                ended()
            }
        }

        fun dismiss() {
            val current = window ?: return
            window = null
            current.setOnDismissListener(null)
            restoreHome()
            val _ = runCatching { current.dismiss() }
        }

        val observer = LifecycleEventObserver { _, event ->
            when (event) {
                Lifecycle.Event.ON_START -> show()
                Lifecycle.Event.ON_STOP, Lifecycle.Event.ON_DESTROY -> dismiss()
                else -> Unit
            }
        }
        // Adding an observer to an already started owner delivers ON_START at once.
        owner.lifecycle.addObserver(observer)
        onDispose {
            owner.lifecycle.removeObserver(observer)
            dismiss()
        }
    }

    // A surface that never comes up on the other display (a display that refuses it) goes back home.
    LaunchedEffect(display.displayId, surfaceHost, started) {
        if (!started) return@LaunchedEffect
        delay(3_000)
        val surface = surfaceHost.surface
        if (!surface.holder.surface.isValid || surface.display?.displayId != display.displayId) {
            ended()
        }
    }
}
