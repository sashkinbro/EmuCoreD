// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

class StaleTemporaryFilesTest {
    @get:Rule val folder = TemporaryFolder()
    private val started = 1_800_000_000_000L

    private fun file(path: String, ageMs: Long) = File(folder.root, path).apply {
        parentFile!!.mkdirs(); writeText("x"); assertTrue(setLastModified(started - ageMs))
    }

    @Test fun copiesOfAKilledProcessGoAndEverythingElseStays() {
        val old = listOf("console-images/image-1.z64", "console-images/game-2.iso", "save-state-imports/a.cst",
            "3ds-renderer-1.recovery", "ds-renderer-1.dss", "texture-import-1.zip").map { file(it, 5_000) }
        val part = file("console-images/parts-1/game.wbf1", 5_000)
        assertTrue(part.parentFile!!.setLastModified(started - 5_000))
        // The game this process opens while the old copies are being deleted.
        val current = file("console-images/image-3.z64", -10)
        val foreign = listOf("release_history.json", "coil3_disk_cache/1", "texture-import-notes.txt").map { file(it, 5_000) }

        StaleTemporaryFiles.delete(folder.root, started)

        old.forEach { assertFalse(it.name, it.exists()) }
        assertFalse(part.parentFile!!.exists())
        (foreign + current).forEach { assertTrue(it.name, it.exists()) }
    }

    @Test fun aFileBehindALinkIsNotTouched() {
        val own = file("games/disc.wbf1", 5_000)
        val parts = File(folder.root, "console-images/parts-2").apply { mkdirs() }
        // Windows gives links only to administrators.
        val linked = runCatching {
            java.nio.file.Files.createSymbolicLink(File(parts, "game.wbf1").toPath(), own.toPath())
        }.isSuccess
        org.junit.Assume.assumeTrue(linked)
        assertTrue(parts.setLastModified(started - 5_000))
        StaleTemporaryFiles.delete(folder.root, started)
        assertFalse(parts.exists())
        assertEquals("x", own.readText())
    }

    @Test fun anEmptyCacheIsFine() = StaleTemporaryFiles.delete(File(folder.root, "none"), started)
}
