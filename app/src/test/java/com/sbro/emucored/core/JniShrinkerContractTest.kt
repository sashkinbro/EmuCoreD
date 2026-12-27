package com.sbro.emucored.core

import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.platform.CoreOptionSchema
import java.io.File
import org.junit.Assert.*
import org.junit.Test

/** Cross-language names cannot be checked by Kotlin's refactoring or JNI symbol resolution. */
class JniShrinkerContractTest {
    private val root = generateSequence(File(requireNotNull(System.getProperty("user.dir"))).canonicalFile) { it.parentFile }
        .first { File(it, "app/proguard-rules.pro").isFile }
    private fun source(path: String) = File(root, path).readText()
    private val rules get() = source("app/proguard-rules.pro")
    private val jniSources get() = listOf(
        "core/n3ds/ecd/src/android/app/src/main/jni", "core/nds/bridge", "app/src/main/cpp"
    ).flatMap { directory -> File(root, directory).walkTopDown().filter { it.extension in setOf("cpp", "h") }.toList() }

    @Test fun dsNativeSurfaceHasAnExplicitNonShrinkingNameContract() {
        assertTrue("DS JNI must remain explicit even when generic native rules or annotations change",
            Regex("""-keep,includedescriptorclasses\s+class\s+com\.sbro\.emucored\.core\.ds\.EmuCoreDsNative\s*\{\s*native\s+<methods>;\s*}""")
                .containsMatchIn(rules))
    }

    @Test fun dsKotlinNativeDeclarationsMatchExportedJniSymbols() {
        val declared = Regex("""external\s+fun\s+(\w+)\s*\(""").findAll(
            source("app/src/main/java/com/sbro/emucored/core/ds/EmuCoreDsNative.kt")
        ).map { it.groupValues[1] }.toSet()
        val exported = Regex("""Java_com_sbro_emucored_core_ds_EmuCoreDsNative_(\w+)\s*\(""").findAll(
            source("core/nds/bridge/ds_jni.cpp")
        ).map { it.groupValues[1] }.toSet()
        assertTrue("Expected the actual DS JNI surface", declared.isNotEmpty())
        assertEquals("A renamed/removed Kotlin method must update the native symbol too", declared, exported)
    }

    @Test fun virtualBoyDeclarationsMatchItsBridge() {
        val declared = Regex("""external\s+fun\s+(\w+)\s*\(""").findAll(
            source("app/src/main/java/com/sbro/emucored/core/vb/EcdVbSessionEngine.kt")
        ).map { it.groupValues[1] }.toSet()
        val exported = Regex("""(?m)^JNI\(\w+,\s*(\w+)\)""").findAll(source("core/vb/bridge/session.cpp"))
            .map { it.groupValues[1] }.toSet()
        assertTrue(declared.isNotEmpty())
        assertEquals(declared, exported)
        assertTrue(rules.contains("com.sbro.emucored.core.vb.EcdVbSessionEngine"))
    }

    @Test fun theBridgeKnowsEveryVirtualBoyChoice() {
        val bridge = source("core/vb/bridge/picture.cpp") + source("core/vb/bridge/session.cpp")
        for (option in CoreOptionSchema.options(ConsolePlatform.VB)) {
            // The ones every frame core has are taken by the shared engine or the shared output.
            if (!option.key.startsWith("colour_") && option.key !in setOf("view_mode", "low_battery")) continue
            assertTrue(option.key, "\"${option.key}\"" in bridge)
            for (value in option.values - setOf("true", "false"))
                assertTrue("${option.key}=$value", "\"$value\"" in bridge)
        }
    }

    @Test fun appClassesResolvedByNativeFindClassKeepTheirFieldsConstructorsAndCallbacks() {
        val classNames = jniSources.flatMap { file ->
            Regex("""FindClass\(\s*"(com/sbro/emucored/[^\"]+)"\s*\)""")
                .findAll(file.readText()).map { it.groupValues[1].replace('/', '.') }.toList()
        }.toSet()
        val keptClasses = Regex("""-keep(?:,[^\s]+)?\s+class\s+([\w.$*]+)\s*\{\s*\*;\s*}""")
            .findAll(rules).map { match ->
                Regex(match.groupValues[1].split('*').joinToString(".*") { Regex.escape(it) })
            }.toList()
        assertTrue("Expected ECD's actual FindClass calls", classNames.isNotEmpty())
        classNames.forEach { name ->
            assertTrue("Native FindClass type lacks a whole-surface keep: $name", keptClasses.any { it.matches(name) })
        }
    }

    @Test fun namedN3dsUpcallsStillHaveStaticKotlinMethods() {
        val kotlinClasses = mapOf(
            "native_class" to "ds/EmuCoreDsNative",
            "s_native_library_class" to "EmuCoreNative",
            "s_disk_cache_progress_class" to "DiskShaderCacheProgress",
            "s_software_keyboard_class" to "SoftwareKeyboard",
            "s_mii_selector_class" to "MiiSelector",
            "s_still_image_camera_helper_class" to "StillImageCameraHelper"
        )
        val upcalls = Regex("""GetStaticMethodID\(\s*(\w+)\s*,\s*"(\w+)"""")
        val found = jniSources.flatMap { upcalls.findAll(it.readText()).toList() }
        assertTrue(found.isNotEmpty())
        fun requireStaticMethod(className: String, method: String) {
            val kotlin = source("app/src/main/java/com/sbro/emucored/core/$className.kt")
            assertTrue("Native upcall $className.$method must stay static and retain its declared name",
                Regex("""@JvmStatic\s+fun\s+${Regex.escape(method)}\s*\(""").containsMatchIn(kotlin))
        }
        found.forEach { match ->
            val className = kotlinClasses[match.groupValues[1]]
            assertNotNull("Map new native callback owner ${match.groupValues[1]} explicitly", className)
            requireStaticMethod(className!!, match.groupValues[2])
        }
        // AndroidUtils expands these macro-table names into GetStaticMethodID calls.
        val utilities = source("core/n3ds/ecd/src/common/android_utils.h")
        val utilitiesMethods = Regex(""""(\w+)"\s*,\s*"\(""").findAll(utilities)
            .map { it.groupValues[1] }.toSet()
        assertTrue(utilitiesMethods.isNotEmpty())
        utilitiesMethods.forEach { requireStaticMethod("EmuCoreNative", it) }
    }
}
