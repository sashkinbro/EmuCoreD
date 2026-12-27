// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.platform.session

/**
 * The right stick as the second D-pad of a Virtual Boy controller. The guest gets buttons and not a position:
 * of positions it sees only the last one in a frame, so a short tap between two frames would be lost.
 */
internal class RightPadDirections {
    private val held = IntArray(4)

    @Synchronized fun reset() = held.fill(0)

    /** Axes are -1..1, positive up. */
    @Synchronized fun update(player: Int, x: Float, y: Float, send: (player: Int, button: EngineButton, pressed: Boolean) -> Unit) {
        if (player !in held.indices) return
        val far = booleanArrayOf(y > THRESHOLD, y < -THRESHOLD, x < -THRESHOLD, x > THRESHOLD)
        for ((index, button) in DIRECTIONS.withIndex()) {
            val bit = 1 shl index
            if ((held[player] and bit != 0) == far[index]) continue
            held[player] = held[player] xor bit
            send(player, button, far[index])
        }
    }

    private companion object {
        /** As far as the core lets the left stick go before it counts as the left D-pad. */
        const val THRESHOLD = 0.4f
        val DIRECTIONS = listOf(EngineButton.RIGHT_UP, EngineButton.RIGHT_DOWN, EngineButton.RIGHT_LEFT, EngineButton.RIGHT_RIGHT)
    }
}
