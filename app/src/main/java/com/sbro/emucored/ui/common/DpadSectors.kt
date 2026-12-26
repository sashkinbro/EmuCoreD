// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common

import androidx.compose.ui.geometry.Rect
import kotlin.math.abs
import kotlin.math.max

/** Eight equal 45 degree sectors around the D-pad centre, so a pure direction is as wide as a diagonal. */
internal object DpadSectors {
    private val NONE = emptySet<OverlayDpadDirection>()
    private val UP = setOf(OverlayDpadDirection.Up)
    private val DOWN = setOf(OverlayDpadDirection.Down)
    private val LEFT = setOf(OverlayDpadDirection.Left)
    private val RIGHT = setOf(OverlayDpadDirection.Right)
    private val UP_LEFT = setOf(OverlayDpadDirection.Up, OverlayDpadDirection.Left)
    private val UP_RIGHT = setOf(OverlayDpadDirection.Up, OverlayDpadDirection.Right)
    private val DOWN_LEFT = setOf(OverlayDpadDirection.Down, OverlayDpadDirection.Left)
    private val DOWN_RIGHT = setOf(OverlayDpadDirection.Down, OverlayDpadDirection.Right)
    private const val TAN_22_5 = 0.41421357f

    /** Directions for a finger [dx], [dy] away from the centre (positive down); empty inside [deadRadius]. */
    fun directions(dx: Float, dy: Float, deadRadius: Float): Set<OverlayDpadDirection> {
        if (dx * dx + dy * dy <= deadRadius * deadRadius) return NONE
        val horizontal = abs(dx) > abs(dy) * TAN_22_5
        val vertical = abs(dy) > abs(dx) * TAN_22_5
        return when {
            horizontal && vertical -> if (dy < 0f) { if (dx < 0f) UP_LEFT else UP_RIGHT } else { if (dx < 0f) DOWN_LEFT else DOWN_RIGHT }
            horizontal -> if (dx < 0f) LEFT else RIGHT
            else -> if (dy < 0f) UP else DOWN
        }
    }
}

/**
 * Four separate arrow buttons that still stand in a cross work as one D-pad: the corners between
 * them press two directions and only the very middle releases everything. Arrows the player has
 * spread around the screen stay ordinary buttons, so [of] returns null for them.
 */
internal class DpadButtonCross private constructor(
    private val bounds: Rect,
    private val centerX: Float,
    private val centerY: Float,
    private val deadRadius: Float
) {
    /** Null outside the cross. */
    fun directionsAt(x: Float, y: Float): Set<OverlayDpadDirection>? =
        if (x < bounds.left || x >= bounds.right || y < bounds.top || y >= bounds.bottom) null
        else DpadSectors.directions(x - centerX, y - centerY, deadRadius)

    companion object {
        private const val MAX_EXTENT_IN_BUTTONS = 3.7f

        fun of(up: Rect?, down: Rect?, left: Rect?, right: Rect?): DpadButtonCross? {
            if (up == null || down == null || left == null || right == null) return null
            val button = max(max(up.width, down.width), max(left.width, right.width))
            if (button <= 0f) return null
            val bounds = Rect(
                minOf(left.left, up.left, down.left), minOf(up.top, left.top, right.top),
                maxOf(right.right, up.right, down.right), maxOf(down.bottom, left.bottom, right.bottom)
            )
            if (bounds.width > button * MAX_EXTENT_IN_BUTTONS || bounds.height > button * MAX_EXTENT_IN_BUTTONS) return null
            val x = (left.center.x + right.center.x) / 2f
            val y = (up.center.y + down.center.y) / 2f
            val slack = button * 0.5f
            val isCross = abs(up.center.x - x) <= slack && abs(down.center.x - x) <= slack &&
                abs(left.center.y - y) <= slack && abs(right.center.y - y) <= slack &&
                up.center.y < y && down.center.y > y && left.center.x < x && right.center.x > x
            return if (isCross) DpadButtonCross(bounds, x, y, button * 0.3f) else null
        }
    }
}
