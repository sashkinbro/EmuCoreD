// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.vb

/**
 * The core invents colours for a game without a colour pack in its mode "game". In the app such a game keeps the red
 * picture of the console, until the player picks other colours.
 */
internal class VbColours(private val hasPack: Boolean, private val set: (key: String, value: String) -> Boolean) {
    private var mode = GAME
    private var tint = RED
    private var packs = true

    /** Every option of the core goes through here; false: the core does not know the key or the value. */
    fun apply(key: String, value: String): Boolean {
        if (!set(key, value)) return false
        when (key) {
            "colour_mode" -> mode = value
            "colour_tint" -> tint = value
            "colour_packs" -> packs = value == "true"
            else -> return true
        }
        val red = mode == GAME && !(hasPack && packs)
        return set("colour_tint", if (red) RED else tint) && set("colour_mode", if (red) "tint" else mode)
    }

    private companion object {
        const val GAME = "game"
        const val RED = "red"
    }
}
