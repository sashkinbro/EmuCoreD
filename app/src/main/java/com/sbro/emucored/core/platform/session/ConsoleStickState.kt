// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.platform.session

/**
 * Last stick positions sent to the guest. Every pad event carries both sticks, but only the one
 * that moved may be forwarded: on a Wii Remote the second stick is the pointer, so repeating its
 * centre would pull the cursor away from the finger that is aiming with it.
 */
internal class ConsoleStickState {
    private val sent = IntArray(8) { UNSENT }

    @Synchronized fun reset() = sent.fill(UNSENT)

    /** Axes are -[FULL]..[FULL] and positive down; [send] gets -1..1 with positive up. */
    @Synchronized fun update(
        player: Int, lx: Int, ly: Int, rx: Int, ry: Int,
        send: (player: Int, x: Float, y: Float, secondary: Boolean) -> Unit
    ) {
        if (player !in 0..3) return
        forward(player, lx, ly, false, send)
        forward(player, rx, ry, true, send)
    }

    private inline fun forward(player: Int, x: Int, y: Int, secondary: Boolean, send: (Int, Float, Float, Boolean) -> Unit) {
        val slot = player * 2 + if (secondary) 1 else 0
        val position = (x and 0xFFFF) or (y shl 16)
        if (sent[slot] == position) return
        sent[slot] = position
        send(player, axis(x), -axis(y), secondary)
    }

    private fun axis(value: Int) = (value / FULL.toFloat()).coerceIn(-1f, 1f)

    companion object {
        /** A fully pushed stick. */
        const val FULL = 32767
        private const val UNSENT = Int.MIN_VALUE
    }
}
