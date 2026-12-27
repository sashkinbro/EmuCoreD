package com.sbro.emucored.core

import com.sbro.emucored.core.platform.CoreId
import com.sbro.emucored.core.platform.CoreOptionSchema
import com.sbro.emucored.core.platform.ConsolePlatform
import java.io.File
import java.nio.file.Files
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** What a user already has on the device keeps working under the ECD names. */
class CoreFoldersTest {
    private fun inFolder(body: (File) -> Unit) {
        val root = Files.createTempDirectory("core-folders").toFile()
        try { body(root) } finally { root.deleteRecursively() }
    }

    @Test fun newInstallationsUseTheNewNames() = inFolder { root ->
        assertEquals(File(root, "n3ds"), CoreFolders.n3ds(root))
        assertEquals(File(root, "consoles/gcwii"), CoreFolders.gcWii(root))
    }

    @Test fun oldInstallationsStayWhereTheirSavesAre() = inFolder { root ->
        File(root, "azahar/sdmc").mkdirs()
        File(root, "consoles/dolphin/GC").mkdirs()
        assertEquals(File(root, "azahar"), CoreFolders.n3ds(root))
        assertEquals(File(root, "consoles/dolphin"), CoreFolders.gcWii(root))
    }

    @Test fun theSettingsFileOfTheGameCubeCoreIsTakenOverOnce() = inFolder { root ->
        val config = File(root, "Config").apply { mkdirs() }
        File(config, "Dolphin.ini").writeText("old")
        CoreFolders.adoptGcWiiConfig(root)
        assertEquals("old", File(config, "Ecd.ini").readText())
        assertFalse(File(config, "Dolphin.ini").exists())
        File(config, "Dolphin.ini").writeText("stale")
        CoreFolders.adoptGcWiiConfig(root)
        assertEquals("old", File(config, "Ecd.ini").readText())
    }

    @Test fun everyCoreAnswersToItsOldNameOnlyForItself() {
        val old = listOf("AZAHAR", "MELONDS", "DOLPHIN", "MGBA", "SAMEBOY", "NESTOPIA", "BSNES", "MUPEN64", "CEMU")
        // Cores after these were ECD from their first day.
        assertEquals(listOf(CoreId.ECD_VB), CoreId.entries.drop(old.size))
        assertTrue(CoreId.ECD_VB.isNamed("ECD_VB"))
        CoreId.entries.zip(old).forEach { (core, name) ->
            assertTrue(core.isNamed(name) && core.isNamed(core.name))
            assertEquals(1, CoreId.entries.count { it.isNamed(name) })
        }
    }

    @Test fun oldVersionsOfTheSameCoreAreNotForeign() {
        assertEquals("ECD", CoreFolders.currentVersion("Azahar"))
        assertEquals("ECD 1.1", CoreFolders.currentVersion("melonDS 1.1"))
        assertEquals("ECD 1.1", CoreFolders.currentVersion("ECD 1.1"))
    }

    @Test fun oldOptionNamesAndValuesAreUnderstood() {
        val snes = CoreOptionSchema.options(ConsolePlatform.SNES).map { it.key }
        assertTrue(CoreOptionSchema.currentKey("bsnes_mode7_scale") in snes)
        assertEquals("volume", CoreOptionSchema.currentKey("volume"))
        assertEquals("dsuudp", N3dsCoreOptions.currentValue("motion_device", "cemuhookudp"))
        assertEquals("motion_emu", N3dsCoreOptions.currentValue("motion_device", "motion_emu"))
    }
}
