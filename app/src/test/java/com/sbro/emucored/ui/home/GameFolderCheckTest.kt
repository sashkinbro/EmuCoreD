package com.sbro.emucored.ui.home

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class GameFolderCheckTest {
    @Test
    fun `a folder that no longer opens is reported and not scanned`() {
        val check = GameFolderCheck.of(listOf("a", "card", "b")) { it != "card" }
        assertEquals(listOf("a", "b"), check.open)
        assertEquals(listOf("card"), check.lost)
    }

    @Test
    fun `nothing is reported while every folder opens`() {
        val check = GameFolderCheck.of(listOf("a", "b")) { true }
        assertTrue(check.lost.isEmpty())
        assertFalse(check.differsFrom(listOf("b", "a")))
    }

    @Test
    fun `a returned folder and a newly lost one both call for a new library`() {
        assertTrue(GameFolderCheck.of(listOf("a", "card")) { true }.differsFrom(listOf("a")))
        assertTrue(GameFolderCheck.of(listOf("a", "card")) { it == "a" }.differsFrom(listOf("a", "card")))
    }

    @Test
    fun `a folder that stays lost does not rebuild the library again`() {
        assertFalse(GameFolderCheck.of(listOf("a", "card")) { it == "a" }.differsFrom(listOf("a")))
        assertFalse(GameFolderCheck.of(listOf("card")) { false }.differsFrom(emptyList()))
    }
}
