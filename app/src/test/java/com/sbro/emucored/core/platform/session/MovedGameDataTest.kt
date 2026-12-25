// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.platform.session

import com.sbro.emucored.core.ArchiveGameIdentity
import com.sbro.emucored.core.platform.ConsolePlatform
import java.io.File
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class MovedGameDataTest {
    @get:Rule val folder = TemporaryFolder()
    private val gba = ConsolePlatform.GBA
    private val old = address("Download/roms", "Metroid (USA).gba")
    private val new = address("Games/GBA", "Metroid (USA).gba")

    private fun address(tree: String, name: String, document: String = "$tree/$name") =
        "content://documents/tree/primary%3A${tree.replace("/", "%2F")}/document/primary%3A" +
            document.replace("/", "%2F").replace(" ", "%20")

    private fun saves(identity: String) =
        File(ConsoleSessionStorage.root(folder.root), "${gba.id}/${ConsoleSessionStorage.identityKey(identity)}")

    private fun writeSave(identity: String, text: String) =
        File(saves(identity).apply { mkdirs() }, "battery.sav").writeText(text)

    private fun writeState(identity: String, slot: Int): File =
        ConsoleSessionStorage.stateFile(folder.root, gba, identity, slot).also {
            it.parentFile!!.mkdirs()
            it.writeText("state $slot")
            File("${it.path}.json").writeText(JSONObject().put("gamePath", identity).put("slot", slot).toString())
            File("${it.path}.png").writeText("picture")
        }

    private fun moved(vararg there: String) = MovedGameData(folder.root) { it in there }

    @Test fun `a moved game keeps its save and its quick saves`() {
        writeSave(old, "progress")
        writeState(old, 0); writeState(old, 3)
        assertEquals(old, moved().adopt(gba, new, emptyList()))
        assertEquals("progress", File(saves(new), "battery.sav").readText())
        for (slot in listOf(0, 3)) {
            val state = ConsoleSessionStorage.stateFile(folder.root, gba, new, slot)
            assertEquals("state $slot", state.readText())
            assertEquals(new, JSONObject(File("${state.path}.json").readText()).getString("gamePath"))
            assertTrue(File("${state.path}.png").isFile)
        }
        assertFalse(saves(old).exists())
        assertFalse(ConsoleSessionStorage.stateFile(folder.root, gba, old, 0).parentFile!!.exists())
    }

    @Test fun `a save without quick saves is found by the play time list or by its own note`() {
        writeSave(old, "progress")
        assertNull(moved().adopt(gba, new, emptyList()))
        assertEquals(old, moved().adopt(gba, new, listOf(old)))
        val third = address("Third", "Metroid (USA).gba")
        assertEquals(new, moved().adopt(gba, third, emptyList()))
        assertEquals("progress", File(saves(third), "battery.sav").readText())
    }

    @Test fun `a second copy of the game does not take the first one's save`() {
        writeSave(old, "progress")
        assertNull(moved(old).adopt(gba, new, listOf(old)))
        assertTrue(File(saves(old), "battery.sav").isFile)
    }

    @Test fun `the same file seen through another folder is the same game`() {
        val parent = address("Download", "", "Download/roms/Metroid (USA).gba")
        writeSave(old, "progress")
        assertEquals(old, moved(old).adopt(gba, parent, listOf(old)))
        assertEquals("progress", File(saves(parent), "battery.sav").readText())
    }

    @Test fun `data the game already has is never replaced`() {
        writeSave(old, "old"); writeSave(new, "new")
        assertNull(moved().adopt(gba, new, listOf(old)))
        assertEquals("new", File(saves(new), "battery.sav").readText())
        assertEquals("old", File(saves(old), "battery.sav").readText())
    }

    @Test fun `another game takes nothing`() {
        writeSave(old, "progress"); writeState(old, 1)
        assertNull(moved().adopt(gba, address("Games", "Zelda.gba"), listOf(old)))
        assertTrue(File(saves(old), "battery.sav").isFile)
    }

    @Test fun `a plain file name counts together with its folder`() {
        assertEquals("Metroid Prime/game.iso", MovedGameData.gameName(address("GC/Metroid Prime", "game.iso")))
        assertEquals("Metroid (USA).gba", MovedGameData.gameName(old))
        val zipped = ArchiveGameIdentity(address("Download", "pack.zip"), "GBA/Metroid (USA).gba").encode()
        assertEquals("Metroid (USA).gba", MovedGameData.gameName(zipped))
    }

    @Test fun `an interrupted move is finished on the next launch`() {
        val state = writeState(old, 2)
        val stopped = File(state.parentFile!!.parentFile, "${ConsoleSessionStorage.identityKey(new)}.moving")
        assertTrue(state.parentFile!!.renameTo(stopped))
        moved().adopt(gba, new, emptyList())
        assertEquals("state 2", ConsoleSessionStorage.stateFile(folder.root, gba, new, 2).readText())
        assertFalse(stopped.exists())
    }
}
