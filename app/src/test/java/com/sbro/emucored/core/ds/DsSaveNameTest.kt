package com.sbro.emucored.core.ds

import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class DsSaveNameTest {
    @get:Rule val folder = TemporaryFolder()
    private lateinit var saves: File
    private lateinit var states: File
    private val oldName = "0123456789abcdef0123456789abcdef"

    @Before fun folders() { saves = folder.newFolder("saves"); states = folder.newFolder("states") }

    private fun header(code: String = "AMCE", version: Int = 0) = ByteArray(0x200).also {
        code.toByteArray(Charsets.ISO_8859_1).copyInto(it, 0x0C)
        it[0x1E] = version.toByte()
    }
    private fun name(header: ByteArray = header(), file: String = "Mario Kart DS (USA).nds", legacy: String = oldName) =
        DsSaveName.resolve(saves, states, header, file, legacy)
    private fun save(name: String, text: String) = File(saves, "$name.sav").writeText(text)
    private fun read(name: String) = File(saves, "$name.sav").readText()
    private fun state(name: String, file: String, text: String) =
        File(states, name).apply { mkdirs() }.let { File(it, file).writeText(text) }

    @Test fun theNameComesFromTheGameAndReadsWell() {
        val name = name()
        assertTrue(name, name.matches(Regex("Mario_Kart_DS_USA_?-AMCE-[0-9a-f]{8}")))
        assertEquals(name, name())
        assertTrue(DsSaveName.title(name).startsWith("Mario_Kart_DS_USA"))
        assertEquals("My-Game-1", DsSaveName.title("My-Game-1"))
    }

    @Test fun anOldSaveAndItsStatesAreTakenOver() {
        save(oldName, "progress"); state(oldName, "slot1.dss", "s"); state(oldName, "slot1.dss.json", "j")
        val name = name()
        assertEquals("progress", read(name))
        assertFalse(File(saves, "$oldName.sav").exists())
        assertFalse(File(states, oldName).exists())
        assertEquals("s", File(states, "$name/slot1.dss").readText())
        assertEquals("j", File(states, "$name/slot1.dss.json").readText())
    }

    @Test fun aMovedOrRenamedFileFindsItsSave() {
        val first = name(); save(first, "progress")
        assertEquals(first, name(legacy = "another-address"))
        assertEquals(first, name(file = "mk.nds", legacy = "another-address"))
    }

    @Test fun aNewVersionInPlaceOfTheOldOneKeepsTheSave() {
        val first = name(); save(first, "progress")
        assertEquals(first, name(header(version = 1)))
        assertNotEquals(first, name(header(version = 1), file = "Other hack.nds"))
        assertNotEquals(first, name(header("ADAE")))
    }

    @Test fun twoSavesOfOneGameBothStay() {
        val first = name(legacy = "a"); save(first, "one"); save(oldName, "two"); state(oldName, "slot1.dss", "s")
        assertEquals(oldName, name())
        assertEquals("one", read(first)); assertEquals("two", read(oldName))
        assertEquals("s", File(states, "$oldName/slot1.dss").readText())
    }

    @Test fun importedStatesFillOnlyFreeSlots() {
        val name = name(); save(name, "progress"); state(name, "slot1.dss", "new")
        state(oldName, "slot1.dss", "old"); state(oldName, "slot1.dss.json", "old"); state(oldName, "slot2.dss", "old2")
        assertEquals(name, name())
        assertEquals("new", File(states, "$name/slot1.dss").readText())
        assertFalse(File(states, "$name/slot1.dss.json").exists())
        assertEquals("old2", File(states, "$name/slot2.dss").readText())
        assertEquals("old", File(states, "$oldName/slot1.dss").readText())
    }

    @Test fun anInterruptedMoveIsFinishedNextTime() {
        val name = name(); save(name, "progress"); state(oldName, "slot3.dss", "s")
        assertEquals(name, name())
        assertEquals("s", File(states, "$name/slot3.dss").readText())
    }

    @Test fun aBrokenFileKeepsTheOldName() = assertEquals(oldName, name(ByteArray(100)))

    @Test fun namesWithoutLatinLettersAndCodesWork() {
        val name = name(header("\u0000\u0000\u0000\u0000"), file = "\u0413\u0440\u0430.nds")
        assertTrue(name, name.matches(Regex("DS-____-[0-9a-f]{8}")))
        save(name, "one")
        assertNotEquals(name, name(header("\u0000\u0000\u0000\u0000", version = 1), file = "\u0406\u043d\u0448\u0430.nds", legacy = "b"))
    }
}
