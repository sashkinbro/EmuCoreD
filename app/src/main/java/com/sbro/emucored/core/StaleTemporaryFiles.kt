// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core

import android.os.Process
import android.os.SystemClock
import java.io.File

/**
 * Copies that a killed process could not delete: Android ends a game that is swiped away without
 * telling it, and the unpacked image of that game would stay in the cache for good.
 */
internal object StaleTemporaryFiles {
    /** Folders that hold nothing but such copies. */
    private val FOLDERS = listOf("console-images", "save-state-imports")
    /** Copies that lie in the cache folder itself, by the start and the end of their names. */
    private val NAMES = listOf(
        "3ds-renderer-" to ".recovery", "ds-renderer-" to ".dss", "wiiu-packs" to ".zip",
        "retroarch-shaders-" to ".zip", "shader-import-" to ".zip",
        "texture-import-" to ".zip", "texture-export-" to ".zip"
    )

    fun processStartedAtMs(): Long =
        System.currentTimeMillis() - (SystemClock.elapsedRealtime() - Process.getStartElapsedRealtime())

    /** Only what is older than this process goes, so a game that is already starting keeps its copy. */
    fun delete(cacheDir: File, startedAtMs: Long) {
        val old = FOLDERS.flatMap { File(cacheDir, it).listFiles().orEmpty().toList() } +
            cacheDir.listFiles().orEmpty().filter { file ->
                file.isFile && NAMES.any { (start, end) -> file.name.startsWith(start) && file.name.endsWith(end) }
            }
        old.filter { it.lastModified() < startedAtMs }.forEach { path ->
            // A folder of disc parts is flat and holds links to the player's own files: unlink, never follow.
            if (path.isDirectory) path.listFiles().orEmpty().forEach { it.delete() }
            path.delete()
        }
    }
}
