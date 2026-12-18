// SPDX-FileCopyrightText: 2026 SBRO
// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.ui.emulation

import android.annotation.SuppressLint
import android.app.Activity
import android.app.Presentation
import android.graphics.Color
import android.graphics.PixelFormat
import android.os.Build
import android.os.Bundle
import android.util.Log
import android.view.Display
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.FrameLayout
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.IntSize
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import com.sbro.emucored.core.EmuCoreNative
import com.sbro.emucored.core.EmulatorBridge
import com.sbro.emucored.core.ds.DsSession

private const val TAG = "SecondaryPresentation"

/**
 * Fullscreen [Presentation] window shown on an external or dual-screen
 * secondary physical display. Owns the secondary [SurfaceView], attaches it
 * through [EmulatorBridge], and maps touch input directly onto whichever
 * console screen currently resides on the secondary display.
 */
@SuppressLint("ClickableViewAccessibility")
internal class SecondaryDisplayPresentation(
    private val hostActivity: Activity,
    display: Display,
    initialIsNds: Boolean,
    initialSwapped: Boolean,
    initialTouchEnabled: Boolean,
    private val onDisplayGone: () -> Unit
) : Presentation(hostActivity, display, android.R.style.Theme_Black_NoTitleBar_Fullscreen) {

    private var isNds: Boolean = initialIsNds
    private var swapped: Boolean = initialSwapped
    private var touchEnabled: Boolean = initialTouchEnabled

    private var surfaceAttached: Boolean = false
    private var ownedSurface: android.view.Surface? = null
    private var surfaceWidth: Int = 0
    private var surfaceHeight: Int = 0
    private var activePointerId: Int? = null
    private var activeTouchNds: Boolean = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setCancelable(false)
        setCanceledOnTouchOutside(false)

        val surfaceView = SurfaceView(context).apply {
            isClickable = false
            isFocusable = false
            isFocusableInTouchMode = false
            setZOrderOnTop(false)
            setZOrderMediaOverlay(false)
            holder.setFormat(PixelFormat.OPAQUE)
            holder.addCallback(object : SurfaceHolder.Callback {
                override fun surfaceCreated(holder: SurfaceHolder) = Unit

                override fun surfaceChanged(
                    holder: SurfaceHolder,
                    format: Int,
                    width: Int,
                    height: Int
                ) {
                    if (width <= 0 || height <= 0 || !holder.surface.isValid) return
                    ownedSurface = holder.surface
                    surfaceWidth = width
                    surfaceHeight = height
                    surfaceAttached = true
                    runCatching {
                        EmulatorBridge.onSecondarySurfaceChanged(holder.surface, width, height)
                    }.onFailure { error ->
                        Log.e(TAG, "onSecondarySurfaceChanged failed", error)
                    }
                }

                override fun surfaceDestroyed(holder: SurfaceHolder) {
                    detachSurface()
                }
            })

            setOnTouchListener { view, event ->
                handleTouch(view.width, view.height, event)
            }
        }

        val root = FrameLayout(context).apply {
            setBackgroundColor(Color.BLACK)
            addView(
                surfaceView,
                FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT
                )
            )
        }
        setContentView(root)

        window?.let { win ->
            win.setFlags(
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or
                    WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or
                    WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
            )
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                win.attributes = win.attributes.apply {
                    layoutInDisplayCutoutMode =
                        WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
                }
            }
            WindowCompat.setDecorFitsSystemWindows(win, false)
            WindowInsetsControllerCompat(win, win.decorView).apply {
                hide(WindowInsetsCompat.Type.systemBars())
                systemBarsBehavior =
                    WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            }
        }
    }

    fun updateState(isNds: Boolean, swapped: Boolean, touchEnabled: Boolean) {
        if (this.isNds != isNds || this.swapped != swapped || this.touchEnabled != touchEnabled) {
            releaseActiveTouch()
            this.isNds = isNds
            this.swapped = swapped
            this.touchEnabled = touchEnabled
        }
    }

    fun releaseActiveTouch() {
        val hadActive = activePointerId != null
        val wasNds = activeTouchNds
        activePointerId = null
        activeTouchNds = false
        if (!hadActive) return
        if (wasNds) {
            val _ = runCatching { DsSession.touch(0, 0, false) }
        } else if (EmuCoreNative.isLoaded) {
            val _ = runCatching { EmuCoreNative.onSecondaryTouchEvent(0f, 0f, false) }
        }
    }

    private fun detachSurface() {
        releaseActiveTouch()
        val detachedSurface = ownedSurface
        ownedSurface = null
        surfaceWidth = 0
        surfaceHeight = 0
        if (surfaceAttached) {
            surfaceAttached = false
            runCatching { EmulatorBridge.onSecondarySurfaceDestroyed(detachedSurface) }
                .onFailure { error -> Log.e(TAG, "onSecondarySurfaceDestroyed failed", error) }
        }
    }

    private fun handleTouch(viewWidth: Int, viewHeight: Int, event: MotionEvent): Boolean {
        if (viewWidth <= 0 || viewHeight <= 0) return false
        if (!touchEnabled || (isNds && swapped)) {
            if (activePointerId != null) {
                releaseActiveTouch()
            }
            return false
        }

        return if (isNds) {
            handleDsTouch(viewWidth, viewHeight, event)
        } else {
            handle3dsTouch(viewWidth, viewHeight, event)
        }
    }

    private fun handleDsTouch(viewWidth: Int, viewHeight: Int, event: MotionEvent): Boolean {
        val viewSize = IntSize(viewWidth, viewHeight)
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                val idx = event.actionIndex
                val point = mapDsSingleScreenTouch(
                    position = Offset(event.getX(idx), event.getY(idx)),
                    size = viewSize,
                    clampToScreen = false
                ) ?: return false
                activePointerId = event.getPointerId(idx)
                activeTouchNds = true
                DsSession.touch(point.x.toInt(), point.y.toInt(), true)
                return true
            }
            MotionEvent.ACTION_MOVE -> {
                val activeId = activePointerId ?: return false
                val idx = event.findPointerIndex(activeId)
                if (idx < 0) return false
                val point = mapDsSingleScreenTouch(
                    position = Offset(event.getX(idx), event.getY(idx)),
                    size = viewSize,
                    clampToScreen = true
                ) ?: return false
                DsSession.touch(point.x.toInt(), point.y.toInt(), true)
                return true
            }
            MotionEvent.ACTION_POINTER_UP -> {
                val activeId = activePointerId ?: return false
                if (event.getPointerId(event.actionIndex) == activeId) {
                    releaseActiveTouch()
                    return true
                }
                return false
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                if (activePointerId != null) {
                    releaseActiveTouch()
                    return true
                }
                return false
            }
            else -> return activePointerId != null
        }
    }

    private fun handle3dsTouch(viewWidth: Int, viewHeight: Int, event: MotionEvent): Boolean {
        if (!EmuCoreNative.isLoaded) return false
        val targetWidth = if (surfaceWidth > 0) surfaceWidth else viewWidth
        val targetHeight = if (surfaceHeight > 0) surfaceHeight else viewHeight
        val containerBounds = Rect(0f, 0f, viewWidth.toFloat(), viewHeight.toFloat())
        return runCatching {
            when (event.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    val idx = event.actionIndex
                    val mapped = mapOverlayTouchToSurface(
                        x = event.getX(idx),
                        y = event.getY(idx),
                        phase = GuestTouchPhase.DOWN,
                        surfaceBoundsInContainer = containerBounds,
                        surfaceWidth = targetWidth,
                        surfaceHeight = targetHeight
                    ) ?: return@runCatching false
                    val handled = EmuCoreNative.onSecondaryTouchEvent(mapped.x, mapped.y, true)
                    if (handled) {
                        activePointerId = event.getPointerId(idx)
                        activeTouchNds = false
                    }
                    handled
                }
                MotionEvent.ACTION_MOVE -> {
                    val activeId = activePointerId ?: return@runCatching false
                    val idx = event.findPointerIndex(activeId)
                    if (idx < 0) return@runCatching false
                    val mapped = mapOverlayTouchToSurface(
                        x = event.getX(idx),
                        y = event.getY(idx),
                        phase = GuestTouchPhase.MOVE,
                        surfaceBoundsInContainer = containerBounds,
                        surfaceWidth = targetWidth,
                        surfaceHeight = targetHeight
                    ) ?: return@runCatching true
                    EmuCoreNative.onSecondaryTouchMoved(mapped.x, mapped.y)
                    true
                }
                MotionEvent.ACTION_POINTER_UP -> {
                    val activeId = activePointerId ?: return@runCatching false
                    if (event.getPointerId(event.actionIndex) == activeId) {
                        releaseActiveTouch()
                        true
                    } else {
                        false
                    }
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    if (activePointerId != null) {
                        releaseActiveTouch()
                        true
                    } else {
                        false
                    }
                }
                else -> activePointerId != null
            }
        }.getOrDefault(false)
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean =
        hostActivity.dispatchKeyEvent(event)

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean =
        hostActivity.dispatchGenericMotionEvent(event)

    override fun onDisplayRemoved() {
        detachSurface()
        onDisplayGone()
        super.onDisplayRemoved()
    }

    override fun onStop() {
        detachSurface()
        super.onStop()
    }
}

/**
 * Manages the lifecycle of [SecondaryDisplayPresentation] on [display], binding
 * it cleanly to the host lifecycle's `ON_START` / `ON_STOP` transitions.
 */
@Composable
internal fun ExternalSecondaryDisplayHost(
    display: Display,
    isNds: Boolean,
    swapped: Boolean,
    touchEnabled: Boolean,
    onPresentationFailed: () -> Unit
) {
    val context = LocalContext.current
    val hostActivity = remember(context) { context.findHostActivity() }
    val lifecycleOwner = LocalLifecycleOwner.current
    val currentFailureCallback by rememberUpdatedState(onPresentationFailed)
    val latestIsNds by rememberUpdatedState(isNds)
    val latestSwapped by rememberUpdatedState(swapped)
    val latestTouchEnabled by rememberUpdatedState(touchEnabled)

    var presentation by remember(hostActivity, display.displayId) {
        mutableStateOf<SecondaryDisplayPresentation?>(null)
    }

    SideEffect {
        presentation?.updateState(isNds, swapped, touchEnabled)
    }

    DisposableEffect(hostActivity, display, lifecycleOwner) {
        if (hostActivity == null || !display.isValid) {
            currentFailureCallback()
            return@DisposableEffect onDispose { }
        }

        var activePresentation: SecondaryDisplayPresentation? = null

        fun showPresentation() {
            if (activePresentation != null || !display.isValid || hostActivity.isFinishing) return
            val created = SecondaryDisplayPresentation(
                hostActivity = hostActivity,
                display = display,
                initialIsNds = latestIsNds,
                initialSwapped = latestSwapped,
                initialTouchEnabled = latestTouchEnabled,
                onDisplayGone = {
                    activePresentation = null
                    presentation = null
                }
            )
            runCatching {
                created.show()
                activePresentation = created
                presentation = created
            }.onFailure { error ->
                Log.w(TAG, "Failed to show SecondaryDisplayPresentation on display ${display.displayId}", error)
                val _ = runCatching { created.dismiss() }
                activePresentation = null
                presentation = null
                currentFailureCallback()
            }
        }

        fun dismissPresentation() {
            val current = activePresentation ?: return
            activePresentation = null
            presentation = null
            val _ = runCatching {
                current.releaseActiveTouch()
                current.dismiss()
            }
        }

        if (lifecycleOwner.lifecycle.currentState.isAtLeast(Lifecycle.State.STARTED)) {
            showPresentation()
        }

        val observer = LifecycleEventObserver { _, event ->
            when (event) {
                Lifecycle.Event.ON_START -> showPresentation()
                Lifecycle.Event.ON_STOP -> dismissPresentation()
                else -> Unit
            }
        }
        lifecycleOwner.lifecycle.addObserver(observer)

        onDispose {
            lifecycleOwner.lifecycle.removeObserver(observer)
            dismissPresentation()
        }
    }
}
