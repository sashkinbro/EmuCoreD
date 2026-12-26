// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.ui.common

import androidx.compose.ui.geometry.Offset

/**
 * Round dead zone of a stick deflection ([value] is at most 1 long). The rest of the travel is
 * stretched over the full range, so leaving the zone starts from zero instead of jumping, and a
 * slight diagonal keeps both of its axes.
 */
internal fun radialDeadZone(value: Offset, deadZone: Float): Offset {
    val length = value.getDistance()
    if (length <= deadZone || length == 0f) return Offset.Zero
    return value * (((length - deadZone) / (1f - deadZone)).coerceAtMost(1f) / length)
}
