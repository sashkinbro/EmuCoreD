// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.platform.CoreOptionSchema
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class WiiUUserFilesTest {
    @Test fun keysAreTakenFromLinesWithCommentsAndNothingElseIs() {
        val a = "00112233445566778899aabbccddeeff"
        val b = "FFEEDDCCBBAA99887766554433221100"
        val found = WiiUUserFiles.keysIn("# list of keys\r\n$a # A game [EUR]\n; $b\n$b\nnot a key\n${a}0\n\n$a")
        assertEquals(setOf(a, b.lowercase()), found.map { it.lowercase() }.toSet())
    }

    @Test fun onlyTheMemoryOfAWiiUIsTaken() {
        assertNull(WiiUUserFiles.commonKeyOf(ByteArray(1024)))
        assertNull(WiiUUserFiles.commonKeyOf(ByteArray(1023)))
        assertNull(WiiUUserFiles.commonKeyOf(ByteArray(1024) { it.toByte() }))
    }

    @Test fun aGameFolderIsRecognisedByItsThreeParts() {
        assertTrue(WiiUTitleFolder.isOne(listOf("Code", "content", "META", "readme.txt")))
        assertFalse(WiiUTitleFolder.isOne(listOf("code", "content")))
        assertEquals("Mario Kart 8.rpx", WiiUTitleFolder.libraryName("Mario Kart 8", "Turbo.rpx"))
        assertEquals("Turbo.rpx", WiiUTitleFolder.libraryName(null, "Turbo.rpx"))
        assertEquals("app.xml", WiiUTitleFolder.libraryName("Mario Kart 8", "app.xml"))
    }

    @Test fun updatesAndAddOnsAreNotGames() {
        assertTrue(WiiUGameMetadataReader.isAddOn("0005000E10101E00"))
        assertTrue(WiiUGameMetadataReader.isAddOn("0005000c10101e00"))
        assertFalse(WiiUGameMetadataReader.isAddOn("0005000010101E00"))
        assertFalse(WiiUGameMetadataReader.isAddOn(null))
    }

    @Test fun theAppOffersExactlyTheOptionsOfTheCore() {
        // Set by the app itself, not by a row in the settings.
        val internal = setOf(WiiUOptions.CUSTOM_DRIVER_PATH, WiiUOptions.GRAPHICS_PACKS, WiiUOptions.CHEATS)
        val core = WiiUOptions.all.filter { it.key !in internal }.associateBy { it.key }
        val app = CoreOptionSchema.options(ConsolePlatform.WIIU).associateBy { it.key }
        assertEquals(core.keys, app.keys)
        for ((key, option) in app) {
            val own = core.getValue(key)
            assertEquals(key, own.default, option.defaultValue)
            assertEquals(key, own.restart, option.restartRequired)
            assertTrue("$key: ${option.values - own.values.toSet()}", own.values.containsAll(option.values))
        }
    }
}
