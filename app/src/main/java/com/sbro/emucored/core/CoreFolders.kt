// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core

import java.io.File

/**
 * The folders with a console's saves and system data. Installations from before the ECD names keep the folder they
 * have: the library, save states and settings of games remember full paths, which must stay the same.
 */
object CoreFolders {
    /** Profiles and backups from before the ECD names carry the old name of the same core. */
    fun currentVersion(stored: String): String =
        listOf("Azahar", "melonDS").firstOrNull(stored::startsWith)?.let { "ECD" + stored.removePrefix(it) } ?: stored

    private const val OLD_N3DS = "azahar"
    private const val OLD_GCWII = "dolphin"
    private const val OLD_GCWII_CONFIG = "Dolphin.ini"

    /** Null for a folder that kept a name from before the ECD ones: the user reads what it is for instead. */
    fun shownName(name: String): String? = name.takeUnless { it == OLD_N3DS || it == OLD_GCWII }

    fun n3ds(filesDirectory: File): File = existingOr(filesDirectory, OLD_N3DS, "n3ds")

    /** GameCube and Wii share one folder. */
    fun gcWii(filesDirectory: File): File = existingOr(File(filesDirectory, "consoles"), OLD_GCWII, "gcwii")

    /** The core's settings file got a new name. */
    fun adoptGcWiiConfig(userDirectory: File) {
        val config = File(userDirectory, "Config")
        val current = File(config, "Ecd.ini")
        val old = File(config, OLD_GCWII_CONFIG)
        if (!current.exists() && old.isFile) old.renameTo(current)
    }

    private fun existingOr(parent: File, old: String, current: String): File =
        File(parent, old).takeIf(File::isDirectory) ?: File(parent, current)
}
