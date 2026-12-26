// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.data

fun PerGameSettings.resolveScreenSwap(ds: Boolean, fallback: Boolean): Boolean =
    if (ds) dsSwapScreens ?: fallback
    else swapScreens ?: coreOptions["swap_screen"]?.toBooleanStrictOrNull() ?: fallback

fun PerGameSettings.withScreenSwap(ds: Boolean, swapped: Boolean): PerGameSettings =
    if (ds) copy(dsSwapScreens = swapped, providedKeys = providedKeys?.plus("dsSwapScreens"))
    else copy(
        swapScreens = swapped,
        coreOptions = coreOptions - "swap_screen",
        providedKeys = providedKeys?.plus("swapScreens")
    )
