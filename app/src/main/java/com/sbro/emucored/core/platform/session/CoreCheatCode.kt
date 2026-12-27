// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.platform.session

import com.sbro.emucored.core.platform.CoreId
import com.sbro.emucored.core.wiiu.WiiUCheat
import java.util.Locale

/** A user-enabled typed block. Unsupported formats must never be auto-detected. */
data class CoreCheatCode(val format: String, val code: String)

object CoreCheatFormats {
    private val formats = mapOf(
        CoreId.ECD_N3DS to setOf("3ds-gateway"),
        CoreId.ECD_WIIU to setOf(WiiUCheat.FORMAT),
        CoreId.ECD_NDS to setOf("nds-action-replay"),
        CoreId.ECD_GCWII to setOf("dolphin-action-replay", "dolphin-gecko"),
        CoreId.ECD_GBA to setOf("gba-codebreaker", "gba-action-replay", "gba-gameshark"),
        CoreId.ECD_GB to setOf("gb-game-genie", "gb-gameshark"),
        CoreId.ECD_NES to setOf("nes-game-genie", "nes-raw-address-value"),
        CoreId.ECD_SNES to setOf("snes-game-genie", "snes-pro-action-replay", "snes-raw-address-value"),
        CoreId.ECD_VB to setOf("vb-raw")
    )
    fun supportsCore(core: CoreId): Boolean = formats[core]?.isNotEmpty() == true
    fun supports(core: CoreId, format: String): Boolean = format in formats[core].orEmpty()
    fun accepts(core: CoreId, cheat: CoreCheatCode): Boolean {
        if (!supports(core, cheat.format) || cheat.code.length !in 1..65_536) return false
        if (cheat.format == WiiUCheat.FORMAT) return WiiUCheat.parse(cheat.code) != null
        val lines = cheat.code.uppercase(Locale.ROOT).lineSequence().map(String::trim).filter(String::isNotEmpty).toList()
        if (lines.isEmpty()) return false
        val pattern = when (cheat.format) {
            "3ds-gateway", "nds-action-replay", "dolphin-action-replay", "dolphin-gecko",
            "gba-action-replay", "gba-gameshark" -> "[0-9A-F]{8} [0-9A-F]{8}"
            "gba-codebreaker" -> "[0-9A-F]{8} [0-9A-F]{4}"
            "gb-gameshark" -> "[0-9A-F]{8}"
            "gb-game-genie" -> "[0-9A-F]{3}-[0-9A-F]{3}(-[0-9A-F]{3})?"
            "nes-game-genie" -> "[APZLGITYEOXUKSVN]{6}([APZLGITYEOXUKSVN]{2})?"
            "nes-raw-address-value" -> "[0-9A-F]{4}:[0-9A-F]{2}(:[0-9A-F]{2})?"
            "snes-game-genie" -> "[0-9A-F]{4}-[0-9A-F]{4}"
            "snes-pro-action-replay" -> "[0-9A-F]{8}"
            "snes-raw-address-value" -> "[0-9A-F]{6}:[0-9A-F]{2}"
            // Work RAM, save RAM or ROM, and one, two or four bytes for it.
            "vb-raw" -> "0[5-7][0-9A-F]{6}:([0-9A-F]{2}|[0-9A-F]{4}|[0-9A-F]{8})"
            else -> return false
        }
        val regex=Regex(pattern)
        return lines.all(regex::matches)
    }
}
