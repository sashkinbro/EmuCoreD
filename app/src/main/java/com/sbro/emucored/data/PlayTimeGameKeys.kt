// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.data

/**
 * The per-game key of the player profile (`games` map and activity `gameKeys`): the normalized
 * serial, or a hash of the launch path for games without one, scoped by platform for the consoles
 * whose serials can collide (see [profileGameKey]). The local play-time log uses the same key so its
 * sessions line up with the profile totals of the same game.
 */
internal fun profilePlayTimeGameKey(serial: String?, gamePath: String, platform: GamePlatform? = null): String =
    profileGameKey(serial, gamePath, platform ?: resolveProfilePlatform(serial, gamePath))
