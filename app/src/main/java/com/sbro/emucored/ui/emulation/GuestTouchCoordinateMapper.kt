// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.ui.emulation

import androidx.compose.ui.geometry.Rect

internal enum class GuestTouchPhase {
    DOWN,
    MOVE,
    UP
}

internal data class MappedGuestTouch(
    val x: Float,
    val y: Float,
    val phase: GuestTouchPhase
)

/**
 * Maps container-relative pointer coordinates (such as the full-screen overlay)
 * into native presentation surface pixel coordinates expected by 3DS / Wii touch handlers.
 */
internal fun mapOverlayTouchToSurface(
    x: Float,
    y: Float,
    phase: GuestTouchPhase,
    surfaceBoundsInContainer: Rect,
    surfaceWidth: Int,
    surfaceHeight: Int
): MappedGuestTouch? {
    if (phase == GuestTouchPhase.UP) {
        return MappedGuestTouch(0f, 0f, GuestTouchPhase.UP)
    }
    if (surfaceWidth <= 0 || surfaceHeight <= 0) {
        return null
    }
    if (surfaceBoundsInContainer.width > 0f && surfaceBoundsInContainer.height > 0f) {
        val localX = x - surfaceBoundsInContainer.left
        val localY = y - surfaceBoundsInContainer.top
        if (phase == GuestTouchPhase.DOWN &&
            (localX < 0f || localY < 0f ||
                localX > surfaceBoundsInContainer.width ||
                localY > surfaceBoundsInContainer.height)
        ) {
            return null
        }
        val nx = (localX / surfaceBoundsInContainer.width).coerceIn(0f, 1f)
        val ny = (localY / surfaceBoundsInContainer.height).coerceIn(0f, 1f)
        return MappedGuestTouch(
            x = nx * surfaceWidth.toFloat(),
            y = ny * surfaceHeight.toFloat(),
            phase = phase
        )
    }
    if (phase == GuestTouchPhase.DOWN &&
        (x < 0f || y < 0f || x > surfaceWidth.toFloat() || y > surfaceHeight.toFloat())
    ) {
        return null
    }
    return MappedGuestTouch(
        x = x.coerceIn(0f, surfaceWidth.toFloat()),
        y = y.coerceIn(0f, surfaceHeight.toFloat()),
        phase = phase
    )
}
