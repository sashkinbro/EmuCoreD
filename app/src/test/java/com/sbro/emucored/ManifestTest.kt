// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored

import com.sbro.emucored.core.ConsoleGameFormats
import com.sbro.emucored.core.platform.ConsolePlatform
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class ManifestTest {
    private val manifest = generateSequence(File("").absoluteFile) { it.parentFile }
        .map { File(it, "app/src/main/AndroidManifest.xml") }.first(File::isFile).readText()

    /** A new activity in the middle of a game closes the game: the dark theme by schedule used to do that. */
    @Test fun aChangeOfTheSystemsLookKeepsTheRunningGame() {
        val handled = Regex("android:configChanges=\"([^\"]*)\"").findAll(manifest).map { it.groupValues[1].split('|') }.toList()
        assertEquals(2, handled.size)
        handled.forEach { assertTrue(it.containsAll(listOf("uiMode", "fontScale", "touchscreen", "orientation", "screenSize", "density"))) }
    }

    @Test fun filesOfEveryConsoleCanBeOpenedWithTheApp() {
        val missing = ConsolePlatform.entries.flatMap { ConsoleGameFormats.profile(it).extensions }.distinct()
            .flatMap { listOf(it, it.uppercase()) }
            .filter { "android:pathPattern=\".*\\\\.$it\"" !in manifest }
        assertEquals(emptyList<String>(), missing)
    }
}
