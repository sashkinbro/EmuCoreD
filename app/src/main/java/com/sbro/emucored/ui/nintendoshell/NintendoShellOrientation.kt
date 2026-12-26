// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: LicenseRef-EmuCoreD-Proprietary
package com.sbro.emucored.ui.nintendoshell

import android.content.pm.ActivityInfo
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalWindowInfo
import com.sbro.emucored.MainActivity
import kotlinx.coroutines.delay

// A split-screen window may never get wider than it is tall; the shell then opens as it is.
private const val LANDSCAPE_WAIT_MS = 1_500L

/**
 * Keeps the screen in landscape while the shell is [active], whatever the app's orientation setting,
 * and tells when the window really is landscape. Until then the shell must not be created: built in
 * a portrait window it showed its first frames upright and spent the intro on the rotation.
 */
@Composable
internal fun rememberShellLandscapeReady(active: Boolean): Boolean {
    val activity = LocalContext.current as? MainActivity
    val token = remember { "nintendoshell_${System.identityHashCode(Any())}" }
    val stillActive by rememberUpdatedState(active)
    DisposableEffect(activity, token, active) {
        if (active) {
            activity?.setOrientationOverride(token, ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE)
        }
        onDispose {
            if (active) {
                if (stillActive) {
                    // The screen went away for a game: it sets its own orientation in a moment.
                    activity?.clearOrientationOverrideDeferred(token)
                } else {
                    activity?.clearOrientationOverride(token)
                }
            }
        }
    }

    var ready by remember(active) { mutableStateOf(false) }
    val window = LocalWindowInfo.current.containerSize
    val landscape = window.width > window.height
    LaunchedEffect(active, landscape) {
        if (!active || ready) return@LaunchedEffect
        if (!landscape) delay(LANDSCAPE_WAIT_MS)
        ready = true
    }
    return active && (ready || landscape)
}
