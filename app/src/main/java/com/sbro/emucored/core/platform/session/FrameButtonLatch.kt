// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.platform.session

/**
 * Keeps a press visible for one whole guest frame. These cores read the pad once per frame, so a
 * press and release that both arrive between two frames would otherwise never be seen.
 * Confined to the core's own thread.
 */
internal class FrameButtonLatch(private val send: (player: Int, button: EngineButton, pressed: Boolean) -> Unit) {
    private val fresh = LongArray(PLAYERS)
    private val releasing = LongArray(PLAYERS)

    fun set(player: Int, button: EngineButton, pressed: Boolean) {
        if (player !in 0 until PLAYERS) return
        val bit = 1L shl button.ordinal
        if (pressed) {
            fresh[player] = fresh[player] or bit
            releasing[player] = releasing[player] and bit.inv()
            send(player, button, true)
        } else if (fresh[player] and bit != 0L) {
            releasing[player] = releasing[player] or bit
        } else {
            send(player, button, false)
        }
    }

    /** The guest has read the pad: deliver the releases that waited for it. */
    fun frameFinished() {
        for (player in 0 until PLAYERS) {
            fresh[player] = 0L
            var waiting = releasing[player]
            if (waiting == 0L) continue
            releasing[player] = 0L
            while (waiting != 0L) {
                val index = waiting.countTrailingZeroBits()
                waiting = waiting and (waiting - 1L)
                send(player, BUTTONS[index], false)
            }
        }
    }

    fun reset() {
        fresh.fill(0L)
        releasing.fill(0L)
    }

    private companion object {
        const val PLAYERS = 4
        val BUTTONS = EngineButton.entries.toTypedArray()
    }
}
