// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.ui.emulation

import android.app.Activity
import android.content.Context
import android.content.ContextWrapper
import android.hardware.display.DisplayManager
import android.os.Handler
import android.os.Looper
import android.view.Display
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.LocalContext
import kotlin.math.roundToInt

private tailrec fun Context.findEmulationHostActivity(): Activity? = when (this) {
    is Activity -> this
    is ContextWrapper -> baseContext.findEmulationHostActivity()
    else -> null
}

internal fun Context.findHostActivity(): Activity? = findEmulationHostActivity()

/**
 * Returns the secondary physical (or presentation) [Display] that should host
 * the second screen when playing DS or 3DS games, or `null` when only one
 * usable display is available.
 */
internal fun findSecondaryDisplay(context: Context): Display? {
    val displayManager = context.getSystemService(DisplayManager::class.java) ?: return null
    val hostDisplayId = context.findHostActivity()?.display?.displayId ?: Display.DEFAULT_DISPLAY
    val allDisplays = displayManager.displays
    if (allDisplays.size <= 1) return null

    val presentationIds = displayManager
        .getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION)
        .mapTo(HashSet()) { it.displayId }

    val descriptors = allDisplays.map { display ->
        val mode = runCatching { display.mode }.getOrNull()
        val displayName = display.name.orEmpty()
        DisplayDescriptor(
            displayId = display.displayId,
            isValid = display.isValid && display.state != Display.STATE_OFF,
            isPresentation = display.displayId in presentationIds ||
                (display.flags and Display.FLAG_PRESENTATION) != 0,
            isPrivate = (display.flags and Display.FLAG_PRIVATE) != 0,
            isVirtual = displayName.contains("Overlay", ignoreCase = true) ||
                displayName.contains("Virtual", ignoreCase = true),
            width = mode?.physicalWidth ?: 0,
            height = mode?.physicalHeight ?: 0,
            name = displayName
        )
    }

    val chosen = selectSecondaryDisplay(descriptors, hostDisplayId) ?: return null
    return allDisplays.firstOrNull { it.displayId == chosen.displayId && it.isValid }
}

internal fun formatSecondaryDisplaySummary(display: Display): String {
    val mode = runCatching { display.mode }.getOrNull()
    val label = display.name?.takeIf { it.isNotBlank() } ?: "#${display.displayId}"
    return if (mode != null && mode.physicalWidth > 0 && mode.physicalHeight > 0) {
        val hz = mode.refreshRate.roundToInt()
        if (hz >= 1) {
            "$label (${mode.physicalWidth}×${mode.physicalHeight} • $hz Hz)"
        } else {
            "$label (${mode.physicalWidth}×${mode.physicalHeight})"
        }
    } else {
        label
    }
}

/**
 * Observes display attach, detach, and property changes on the main looper and
 * resolves the current secondary display for the active host activity.
 */
@Composable
internal fun rememberSecondaryDisplay(): Display? {
    val context = LocalContext.current
    val displayManager = remember(context) {
        context.getSystemService(DisplayManager::class.java)
    }
    var secondaryDisplay by remember(context) { mutableStateOf(findSecondaryDisplay(context)) }

    DisposableEffect(context, displayManager) {
        secondaryDisplay = findSecondaryDisplay(context)
        if (displayManager == null) {
            onDispose { }
        } else {
            val hostDisplayId = context.findHostActivity()?.display?.displayId ?: Display.DEFAULT_DISPLAY
            val listener = object : DisplayManager.DisplayListener {
                override fun onDisplayAdded(displayId: Int) {
                    secondaryDisplay = findSecondaryDisplay(context)
                }

                override fun onDisplayRemoved(displayId: Int) {
                    secondaryDisplay = findSecondaryDisplay(context)
                }

                override fun onDisplayChanged(displayId: Int) {
                    // The game's own display reports brightness and refresh rate changes all the time.
                    if (displayId == hostDisplayId) return
                    secondaryDisplay = findSecondaryDisplay(context)
                }
            }
            displayManager.registerDisplayListener(listener, Handler(Looper.getMainLooper()))
            onDispose {
                displayManager.unregisterDisplayListener(listener)
            }
        }
    }

    return secondaryDisplay
}
