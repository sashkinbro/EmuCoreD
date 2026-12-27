package com.sbro.emucored.core.platform

import com.sbro.emucored.core.platform.session.EngineButton
import com.sbro.emucored.core.platform.session.RightPadDirections
import org.junit.Assert.assertEquals
import org.junit.Test

class RightPadDirectionsTest {
    private val sent = mutableListOf<Triple<Int, EngineButton, Boolean>>()
    private val pad = RightPadDirections()
    private fun update(x: Float, y: Float, player: Int = 0): List<Triple<Int, EngineButton, Boolean>> {
        sent.clear()
        pad.update(player, x, y) { p, button, pressed -> sent += Triple(p, button, pressed) }
        return sent.toList()
    }

    @Test fun eachDirectionIsPressedAndReleasedOnce() {
        for ((x, y, button) in listOf(Triple(0f, 1f, EngineButton.RIGHT_UP), Triple(0f, -1f, EngineButton.RIGHT_DOWN),
            Triple(-1f, 0f, EngineButton.RIGHT_LEFT), Triple(1f, 0f, EngineButton.RIGHT_RIGHT))) {
            assertEquals(listOf(Triple(0, button, true)), update(x, y))
            assertEquals(emptyList<Any>(), update(x, y))
            assertEquals(listOf(Triple(0, button, false)), update(0f, 0f))
        }
    }

    @Test fun aDiagonalHoldsTwoAndASmallTiltNone() {
        assertEquals(emptyList<Any>(), update(0.3f, -0.3f))
        assertEquals(setOf(EngineButton.RIGHT_UP, EngineButton.RIGHT_RIGHT), update(0.7f, 0.7f).map { it.second }.toSet())
        assertEquals(listOf(Triple(0, EngineButton.RIGHT_UP, false)), update(1f, 0f))
    }

    @Test fun playersAreSeparateAndANewGuestStartsWithNothingHeld() {
        update(1f, 0f)
        assertEquals(listOf(Triple(1, EngineButton.RIGHT_RIGHT, true)), update(1f, 0f, player = 1))
        assertEquals(emptyList<Any>(), update(1f, 0f, player = 4))
        pad.reset()
        assertEquals(listOf(Triple(0, EngineButton.RIGHT_RIGHT, true)), update(1f, 0f))
    }

    /** The bridge of the core knows the buttons by their numbers. */
    @Test fun buttonNumbersStayWhereTheCoreExpectsThem() {
        assertEquals(listOf(34, 35, 36, 37), listOf(EngineButton.RIGHT_UP, EngineButton.RIGHT_DOWN,
            EngineButton.RIGHT_LEFT, EngineButton.RIGHT_RIGHT).map { it.ordinal })
    }
}
