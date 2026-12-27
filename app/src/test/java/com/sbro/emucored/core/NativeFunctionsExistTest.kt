// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: LicenseRef-EmuCoreD-Proprietary
package com.sbro.emucored.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

/** A native function without a body in the cores builds well and fails only when it is called: the 3DS cameras had two. */
class NativeFunctionsExistTest {
    @Test fun everyNativeFunctionHasABodyInTheCores() {
        val root = generateSequence(File("").absoluteFile) { it.parentFile }.first { File(it, "settings.gradle.kts").isFile }
        val declared = listOf("app/src/main/java", "core/wiiu/android/src/main/java", "native-ui/android/src/main/java")
            .flatMap { File(root, it).walkTopDown().filter { file -> file.extension == "kt" } }
            .flatMap { file -> Regex("external fun (\\w+)").findAll(file.readText()).map { it.groupValues[1] to file.name } }
        assertTrue(declared.size > 200)
        val folders = listOf("app/src/main/cpp", "native-ui/android/src/main/cpp", "core/common", "core/n3ds/ecd/src/android/app/src/main/jni") +
            listOf("nds", "gcwii", "gba", "gb", "nes", "snes", "n64", "wiiu", "vb", "n3ds").map { "core/$it/bridge" }
        val words = folders.flatMap { File(root, it).walkTopDown().filter { file -> file.extension in setOf("cpp", "h", "c", "hpp", "inc") } }
            .flatMapTo(HashSet()) { file -> Regex("\\w+").findAll(file.readText()).map { it.value } }
        val names = words.flatMapTo(HashSet()) { listOf(it, it.substringAfterLast('_')) }
        assertEquals(emptyList<Pair<String, String>>(), declared.filter { it.first !in names })
    }
}
