package com.sbro.emucored.data.drive

import org.junit.Assert.*
import org.junit.Test

class ConsoleBackupPathsTest {
    private val hash = "a".repeat(64)
    @Test fun includesNintendo64SavesButNotRomImages() {
        assertTrue(ConsoleBackupPaths.allowed("console-data/n64/$hash/battery.srm"))
        assertTrue(ConsoleBackupPaths.allowed("console-states/n64/$hash/n64_${hash}_slot1.ecs"))
        assertFalse(ConsoleBackupPaths.allowed("console-data/n64/$hash/game.z64"))
    }
    @Test fun includesRealUserStatesBatteriesAndGcWiiGameSaves() {
        listOf("console-states/wii/$hash/wii_${hash}_slot0.ecs",
            "console-states/gba/$hash/gba_${hash}_slot10.ecs.png",
            "console-data/gb/$hash/battery.sav", "console-data/nes/$hash/battery.sav.fds.ups",
            "console-states/vb/$hash/vb_${hash}_slot1.ecs", "console-data/vb/$hash/battery.sav",
            "console-data/snes/$hash/game.srm", "ds-states/Contra_4/slot1.dss.json",
            "ds-saves/Contra_4.sav", "console-gcwii/GC/MemoryCardA.USA.raw",
            "console-gcwii/GC/USA/Card A/01-GAME.gci", "console-gcwii/Wii/title/00010000/524d4745/data/save.bin")
            .forEach { assertTrue(it, ConsoleBackupPaths.allowed(it)) }
        assertEquals("save-states", ConsoleBackupPaths.category("console-states"))
        assertEquals("memory-cards", ConsoleBackupPaths.category("console-gcwii"))
    }

    @Test fun backupsFromBeforeTheEcdNamesAreStillAccepted() {
        assertEquals("console-gcwii/GC/MemoryCardA.USA.raw", ConsoleBackupPaths.currentName("console-dolphin/GC/MemoryCardA.USA.raw"))
        assertEquals("ds-saves/dolphin.sav", ConsoleBackupPaths.currentName("ds-saves/dolphin.sav"))
        assertFalse(ConsoleBackupPaths.allowed("console-dolphin/GC/MemoryCardA.USA.raw"))
    }

    @Test fun excludesFirmwareKeysRomsCachesAndInvalidStateNamespaces() {
        listOf("console-data/firmware/disksys.rom", "console-data/gba/$hash/game.gba",
            "console-gcwii/GC/IPL.bin", "console-gcwii/Wii/keys.bin",
            "console-gcwii/Wii/title/00000001/00000002/data/firmware.bin",
            "console-gcwii/Wii/title/00010000/524d4745/content/title.app",
            "console-gcwii/Cache/state.raw", "ds-states/../slot1.dss",
            "console-states/gba/$hash/nes_${hash}_slot1.ecs", "console-states/gba/$hash/gba_${hash}_slot11.ecs",
            "console-states/gba/$hash/../../escape.ecs", "console-data/gb/$hash/.battery.sav")
            .forEach { assertFalse(it, ConsoleBackupPaths.allowed(it)) }
    }

    @Test fun wiiUBackupHoldsSavesAndNeverKeysOrTheConsolesOwnFiles() {
        val save = "console-wiiu/mlc01/usr/save/00050000/10101e00"
        for (name in listOf("$save/user/80000001/rp_1.sav", "$save/user/common/data.bin", "$save/meta/meta.xml"))
            assertTrue(name, ConsoleBackupPaths.allowed(name))
        assertEquals("memory-cards", ConsoleBackupPaths.category("console-wiiu"))
        for (name in listOf("console-wiiu/keys.txt", "console-wiiu/otp.bin", "console-wiiu/log.txt",
            "console-wiiu/mlc01/usr/title/0005000e/10101e00/code/app.rpx",
            "console-wiiu/mlc01/usr/save/system/act/80000001/account.dat",
            "$save/user/../../../../keys.txt", "$save/user/x.tmp", "$save/user"))
            assertFalse(name, ConsoleBackupPaths.allowed(name))
    }
}
