// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class WiiUOptionsTest {
    private fun source(name: String) = File("../coreWiiU/bridge/$name").readText()

    /** The bridge's table, read from its source and written out the way the Kotlin one is. */
    @Test fun `both tables are the same`() {
        val row = Regex("""\{"(\w+)", "([^"]*)", "([^"]*)", (true|false)\},""")
        val native = row.findAll(source("WiiUOptions.cpp")).map {
            val (key, default, values, restart) = it.destructured
            val range = Regex("""(\d+)\.\.(\d+)/(\d+)""").matchEntire(values)?.destructured
            val list = when {
                values == "*" -> emptyList()
                range != null -> range.let { (from, to, step) -> (from.toInt()..to.toInt() step step.toInt()).map(Int::toString) }
                else -> values.split(",")
            }
            listOf(key, default, list, restart.toBoolean())
        }.toList()
        assertEquals(native, WiiUOptions.all.map { listOf(it.key, it.default, it.values, it.restart) })
    }

    @Test fun `defaults are allowed values and keys are unique`() {
        assertTrue(WiiUOptions.all.all { it.accepts(it.default) })
        assertEquals(WiiUOptions.all.size, WiiUOptions.all.map { it.key }.toSet().size)
    }

    @Test fun `resolve drops unknown keys and falls back from bad values`() {
        val values = WiiUOptions.resolve(mapOf("resolution" to "2", "volume" to "900", "dual_core" to "true"))
        assertEquals("2", values["resolution"])
        assertEquals("100", values["volume"])
        assertFalse("dual_core" in values)
        assertEquals(WiiUOptions.all.size, values.size)
    }

    @Test fun `events and buttons match the bridge`() {
        val events = Regex("""^\t\t(\w+) = (\d+),""", RegexOption.MULTILINE)
            .findAll(source("WiiUBridge.h").substringAfter("enum class Event").substringBefore("};"))
            .associate { it.groupValues[1] to it.groupValues[2].toInt() }
        assertEquals(mapOf("Rumble" to WiiUEvent.RUMBLE, "KeyboardShow" to WiiUEvent.KEYBOARD_SHOW, "KeyboardHide" to WiiUEvent.KEYBOARD_HIDE,
            "GameExited" to WiiUEvent.GAME_EXITED, "CoreMessage" to WiiUEvent.CORE_MESSAGE, "PackApplied" to WiiUEvent.PACK_APPLIED,
            "DriverFallback" to WiiUEvent.DRIVER_FALLBACK,
            "CheatsNotForThisVersion" to WiiUEvent.CHEATS_NOT_FOR_THIS_VERSION), events)
        val buttons = Regex("""VPADController::kButtonId_(\w+)""")
            .findAll(source("WiiUInput.cpp").substringAfter("kGamePad[] = {").substringBefore("};")).map { it.groupValues[1] }.toList()
        assertEquals(WiiUPad.PLUS, 1 shl buttons.indexOf("Plus"))
        assertEquals(WiiUPad.HOME, 1 shl buttons.indexOf("Home"))
        assertEquals(WiiUPad.RIGHT, 1 shl buttons.indexOf("Right"))
        assertEquals(WiiUPad.MIC, 1 shl buttons.lastIndex)
    }

    @Test fun `every error the bridge can give is listed`() {
        val known = listOf(WiiUErrors.MISSING_DISC_KEY, WiiUErrors.NO_TICKET, WiiUErrors.MISSING_COMMON_KEY, WiiUErrors.BASE_FILES_MISSING,
            WiiUErrors.BAD_GAME_FILES, WiiUErrors.UNKNOWN_FORMAT, WiiUErrors.FILE_UNREADABLE, WiiUErrors.VULKAN_UNAVAILABLE,
            WiiUErrors.VULKAN_UNSUPPORTED, WiiUErrors.INITIALIZATION_FAILED, WiiUErrors.SESSION_BUSY)
        val used = Regex(""""(wiiu_\w+)"""").findAll(source("WiiUProbe.cpp") + source("WiiURuntime.cpp")).map { it.groupValues[1] }.toSet()
        assertEquals(known.toSet(), used)
    }

    @Test fun `packs are written the way the bridge reads them`() = assertEquals("Game/Resolution\t=1920x1080\tShadows=High\nGame/Fps",
        WiiUGraphicPack.encode(listOf(WiiUGraphicPack("Game/Resolution", linkedMapOf("" to "1920x1080", "Shadows" to "High")), WiiUGraphicPack("Game/Fps"))))

    @Test fun `document paths go to the core and back`() {
        val uri = "content://com.android.externalstorage.documents/tree/primary%3AGames/document/primary%3AGames%2FFoo%2Fcode"
        val path = WiiUDocuments.toCorePath(uri)
        assertTrue(path.endsWith("primary%3AGames/Foo/code"))
        assertEquals(uri, WiiUDocuments.fromCorePath(path))
        assertEquals("/sdcard/a%2Fb.wua", WiiUDocuments.toCorePath("/sdcard/a%2Fb.wua"))
    }

    @Test fun `touch lands in the picture only`() {
        assertEquals(0.5f to 0.5f, WiiUTouchArea.toGamePad(1200f, 540f, 2400, 1080, false))
        assertEquals(0f to 0f, WiiUTouchArea.toGamePad(240f, 0f, 2400, 1080, false))
        assertNull(WiiUTouchArea.toGamePad(100f, 540f, 2400, 1080, false))
        assertEquals(0f to 0.5f, WiiUTouchArea.toGamePad(0f, 540f, 2400, 1080, true))
        assertNull(WiiUTouchArea.toGamePad(1f, 1f, 0, 0, true))
    }

    @Test fun `title info`() {
        assertNull(WiiUTitleInfo.of(null, null))
        val info = WiiUTitleInfo.of(arrayOf("", "0005000010143500", "Name", "", "wua", "32"), intArrayOf(1, 2, 7, 8))!!
        assertNull(info.error)
        assertNull(info.region)
        assertEquals(32, info.version)
        assertEquals(listOf(7, 8), info.icon!!.toList())
        assertNull(WiiUTitleInfo.of(arrayOf("wiiu_no_ticket", "", "", "", "", "0"), intArrayOf(5, 5, 1))!!.icon)
    }

    @Test fun `sensor axes follow the screen`() {
        val out = FloatArray(3)
        WiiUMotion.toScreen(floatArrayOf(1f, 2f, 3f), 1, 1f, out)
        assertEquals(listOf(-2f, 1f, 3f), out.toList())
        WiiUMotion.toScreen(floatArrayOf(1f, 2f, 3f), 3, 2f, out)
        assertEquals(listOf(4f, -2f, 6f), out.toList())
    }
}
