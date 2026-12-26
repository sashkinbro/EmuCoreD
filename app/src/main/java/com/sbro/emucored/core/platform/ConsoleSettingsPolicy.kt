// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.platform

enum class SettingsCategory {
    General, Graphics, DualScreen, Controls, Emulation, Audio, Multiplayer, Library, Customization, GameMenu, Updates, Pro, About
}

object ConsoleSettingsPolicy {
    private val shared = setOf(SettingsCategory.General, SettingsCategory.Library, SettingsCategory.Customization,
        SettingsCategory.Updates, SettingsCategory.Pro, SettingsCategory.About)

    fun categories(
        platform: ConsolePlatform,
        hasSecondaryDisplay: Boolean = false
    ): List<SettingsCategory> = SettingsCategory.entries.filter { category ->
        when {
            category == SettingsCategory.DualScreen -> hasSecondaryDisplay
            category in shared -> true
            category == SettingsCategory.Multiplayer -> platform == ConsolePlatform.N3DS
            category == SettingsCategory.Audio -> platform != ConsolePlatform.NDS
            else -> true
        }
    }

    fun normalizeCategory(
        platform: ConsolePlatform,
        selected: SettingsCategory,
        hasSecondaryDisplay: Boolean = false
    ): SettingsCategory =
        selected.takeIf { it in categories(platform, hasSecondaryDisplay) } ?: SettingsCategory.General
}
