// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.gcwii

/**
 * The GameCube's L and R report how far they are pulled and click at the bottom of their travel;
 * games use the two apart (Super Mario Sunshine sprays on the move only at a half pull).
 * A shoulder button, a touch button and a key pull all the way.
 */
internal class GameCubeTriggers(private val send: (player: Int, right: Boolean, pull: Float, click: Boolean) -> Unit) {
    private class Side { var shoulder = false; var trigger = false; var analog = false; var pull = 0f; var sent = 0f; var clicked = false }
    private val sides = Array(4) { Array(2) { Side() } }

    @Synchronized fun shoulder(player: Int, right: Boolean, pressed: Boolean) = change(player, right) { shoulder = pressed }
    @Synchronized fun trigger(player: Int, right: Boolean, pressed: Boolean) = change(player, right) {
        trigger = pressed
        if (!pressed) analog = false
    }
    /** How far an analog trigger is pulled, 0..1; told before the press itself. */
    @Synchronized fun pull(player: Int, right: Boolean, value: Float) =
        change(player, right) {
            pull = if (value.isFinite()) value.coerceIn(0f, 1f) else 0f
            // From here the axis speaks for the press: it is back at zero a moment before the release.
            if (pull > 0f) analog = true
        }

    @Synchronized fun reset() = sides.forEach { pair -> pair.forEach { side ->
        side.shoulder = false; side.trigger = false; side.analog = false; side.pull = 0f; side.sent = 0f; side.clicked = false
    } }

    private inline fun change(player: Int, right: Boolean, edit: Side.() -> Unit) {
        val side = sides.getOrNull(player)?.get(if (right) 1 else 0) ?: return
        side.edit()
        val value = when {
            side.shoulder -> 1f
            side.trigger && !side.analog -> 1f
            else -> side.pull
        }
        val click = value >= CLICK
        if (value == side.sent && click == side.clicked) return
        side.sent = value
        side.clicked = click
        send(player, right, value, click)
    }

    companion object {
        /** Not every pad reaches the very end of its range. */
        const val CLICK = 0.9f
    }
}
