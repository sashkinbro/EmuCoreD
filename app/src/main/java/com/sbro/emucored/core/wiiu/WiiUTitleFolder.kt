// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

/** A Wii U game as a folder: the program lies in "code", everything it loads in "content", its name in "meta". */
object WiiUTitleFolder {
    const val CODE = "code"
    private val parts = setOf(CODE, "content", "meta")

    fun isOne(children: Collection<String>): Boolean = children.mapTo(HashSet()) { it.lowercase() }.containsAll(parts)

    /** The program is called red-pro2.rpx or the like; the library names it after the game's folder. */
    fun libraryName(gameFolder: String?, fileName: String): String =
        if (gameFolder != null && isProgram(fileName)) "$gameFolder.rpx" else fileName

    fun isProgram(fileName: String): Boolean = fileName.substringAfterLast('.', "").equals("rpx", ignoreCase = true)
}
