// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.platform

import com.sbro.emucored.data.GamePlatform

enum class CoreId(private val oldName: String? = null) {
    ECD_N3DS("AZAHAR"), ECD_NDS("MELONDS"), ECD_GCWII("DOLPHIN"), ECD_GBA("MGBA"), ECD_GB("SAMEBOY"),
    ECD_NES("NESTOPIA"), ECD_SNES("BSNES"), ECD_N64("MUPEN64"), ECD_WIIU("CEMU"),
    ECD_VB;

    /** Save states written before the ECD names carry the old one. */
    fun isNamed(value: String): Boolean = value == name || value == oldName
}

/** Product identities are independent of engines: one engine can emulate several consoles. */
enum class ConsolePlatform(
    val id: String,
    val core: CoreId,
    val catalogPlatformId: Int,
    val isLaunchable: Boolean,
    val catalogPlatformIds: Set<Int> = setOf(catalogPlatformId)
) {
    N3DS("3ds", CoreId.ECD_N3DS, 37, true, setOf(37, 137)),
    NDS("nds", CoreId.ECD_NDS, 20, true, setOf(20, 159)),
    N64("n64", CoreId.ECD_N64, 4, true),
    GAMECUBE("gamecube", CoreId.ECD_GCWII, 21, true),
    WII("wii", CoreId.ECD_GCWII, 5, true),
    WIIU("wiiu", CoreId.ECD_WIIU, 41, true),
    GBA("gba", CoreId.ECD_GBA, 24, true),
    GB("gb", CoreId.ECD_GB, 33, true),
    GBC("gbc", CoreId.ECD_GB, 22, true),
    NES("nes", CoreId.ECD_NES, 18, true, setOf(18, 99)),
    SNES("snes", CoreId.ECD_SNES, 19, true, setOf(19, 58)),
    VB("vb", CoreId.ECD_VB, 87, true);

    companion object {
        fun fromId(id: String?): ConsolePlatform? = entries.firstOrNull { it.id == id }
        fun fromCatalogPlatformId(id: Int): ConsolePlatform? = entries.firstOrNull { id in it.catalogPlatformIds }

        fun fromGamePlatform(platform: GamePlatform): ConsolePlatform = valueOf(platform.name)

        /** Candidate discovery only. Disc/executable headers must resolve ambiguous containers. */
        fun candidatesForFileName(name: String): Set<ConsolePlatform> {
            return com.sbro.emucored.core.ConsoleGameFormats.candidatesForFileName(name)
        }
    }
}
