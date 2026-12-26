// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.nintendoui

import kotlin.math.abs

/**
 * Turns a D-pad hat or a stick into one of the four shell directions. Pressing needs a clear push,
 * letting go a clear return, so a stick resting near the edge does not flicker between the two.
 */
class HeldDirection {
    var direction: Int = NONE
        private set

    /** Returns true when the direction changed. */
    fun update(x: Float, y: Float): Boolean {
        val strongest = maxOf(abs(x), abs(y))
        val next = when {
            strongest < RELEASE -> NONE
            strongest < PRESS -> if (direction == NONE) NONE else resolve(x, y)
            else -> resolve(x, y)
        }
        if (next == direction) return false
        direction = next
        return true
    }

    fun release() {
        direction = NONE
    }

    private fun resolve(x: Float, y: Float): Int = if (abs(y) >= abs(x)) {
        if (y < 0f) NintendoShellHost.KEY_UP else NintendoShellHost.KEY_DOWN
    } else {
        if (x < 0f) NintendoShellHost.KEY_LEFT else NintendoShellHost.KEY_RIGHT
    }

    companion object {
        const val NONE = -1
        private const val PRESS = 0.55f
        private const val RELEASE = 0.35f
    }
}
