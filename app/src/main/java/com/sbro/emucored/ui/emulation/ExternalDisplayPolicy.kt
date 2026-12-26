// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.ui.emulation

import com.sbro.emucored.data.AppPreferences
import com.sbro.emucored.data.GamePlatform

/** Consoles with a second screen of their own, which gets a window or a display. */
internal val TWO_SCREEN_PLATFORMS = setOf(GamePlatform.N3DS, GamePlatform.NDS, GamePlatform.WIIU)

internal data class DisplayDescriptor(
    val displayId: Int,
    val isValid: Boolean,
    val isPresentation: Boolean,
    val isPrivate: Boolean,
    val isVirtual: Boolean,
    val width: Int,
    val height: Int,
    val name: String
)

/**
 * Selects the secondary physical display for dual-screen consoles.
 *
 * Accepts standard presentation displays and, when the app runs on a secondary
 * display (such as a dual-screen handheld screen), allows targeting the default
 * display as well while excluding the host display itself and private displays.
 * A handheld may leave its built-in second screen unmarked, so a real screen that is on is taken
 * too when no presentation display is there.
 */
internal fun selectSecondaryDisplay(
    displays: List<DisplayDescriptor>,
    hostDisplayId: Int
): DisplayDescriptor? = displays
    .asSequence()
    .filter { descriptor ->
        descriptor.isValid &&
            descriptor.displayId != hostDisplayId &&
            !descriptor.isPrivate &&
            (descriptor.isPresentation || !descriptor.isVirtual)
    }
    .sortedWith(compareBy<DisplayDescriptor> { !it.isPresentation && it.displayId != 0 }.thenBy { it.isVirtual }.thenBy { it.displayId })
    .firstOrNull()

/**
 * Resolves whether external dual-display output should be active for [platform].
 */
internal fun resolveExternalDisplayActive(
    platform: GamePlatform,
    externalDisplayMode: Int,
    hasSecondaryDisplay: Boolean
): Boolean = platform in TWO_SCREEN_PLATFORMS &&
    externalDisplayMode == AppPreferences.EXTERNAL_DISPLAY_MODE_AUTO &&
    hasSecondaryDisplay

/**
 * Resolves whether the secondary physical display should render a companion dashboard
 * or info overlay when running single-screen consoles (GBA, SNES, N64, GameCube, Wii, etc.).
 */
internal fun resolveCompanionDisplayActive(
    platform: GamePlatform,
    companionDisplayMode: Int,
    hasSecondaryDisplay: Boolean
): Boolean = platform !in TWO_SCREEN_PLATFORMS &&
    AppPreferences.normalizeCompanionDisplayMode(companionDisplayMode) !=
    AppPreferences.COMPANION_DISPLAY_MODE_OFF &&
    hasSecondaryDisplay
