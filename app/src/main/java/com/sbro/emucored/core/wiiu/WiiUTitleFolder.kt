// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

/**
 * A Wii U game as a folder: the program lies in "code", everything it loads in "content", its name in "meta". Or as the
 * package the console installs: title.tmd says what it is, title.tik has its key and the .app files the rest.
 */
object WiiUTitleFolder {
    const val CODE = "code"
    private val parts = setOf(CODE, "content", "meta")

    fun isOne(children: Collection<String>): Boolean = children.mapTo(HashSet()) { it.lowercase() }.containsAll(parts)

    /** The program is called red-pro2.rpx or the like; the library names it after the game's folder. */
    fun libraryName(gameFolder: String?, fileName: String): String =
        when {
            gameFolder == null -> fileName
            isProgram(fileName) -> "$gameFolder.rpx"
            isPackage(fileName) -> "$gameFolder.tmd"
            else -> fileName
        }

    fun isPackage(fileName: String): Boolean = fileName.equals("title.tmd", ignoreCase = true)

    /** False for the package of another console, an update or an add-on. [start] is the beginning of its title.tmd. */
    fun isGamePackage(start: ByteArray): Boolean {
        if (start.size < PACKAGE_START) return false
        val type = (0 until 4).fold(0) { value, i -> (value shl 8) or (start[TITLE_ID_OFFSET + i].toInt() and 0xFF) }
        return type == 0x00050000 || type == 0x00050002 // a demo
    }
    private const val TITLE_ID_OFFSET = 0x18C
    const val PACKAGE_START = TITLE_ID_OFFSET + 8

    fun isProgram(fileName: String): Boolean = fileName.substringAfterLast('.', "").equals("rpx", ignoreCase = true)
}
