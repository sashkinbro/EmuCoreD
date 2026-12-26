// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.home

/** The folders the user added, split into those the app can open now and those it has lost. */
internal data class GameFolderCheck(val open: List<String>, val lost: List<String>) {
    /** True when the library was built from other folders than the ones that open now. */
    fun differsFrom(libraryFolders: List<String>): Boolean = open.toSet() != libraryFolders.toSet()

    companion object {
        inline fun of(folders: List<String>, canOpen: (String) -> Boolean): GameFolderCheck {
            val (open, lost) = folders.partition(canOpen)
            return GameFolderCheck(open, lost)
        }
    }
}
