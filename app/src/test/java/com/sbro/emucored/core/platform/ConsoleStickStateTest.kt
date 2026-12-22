package com.sbro.emucored.core.platform

import com.sbro.emucored.core.dolphin.DolphinSessionEngine
import com.sbro.emucored.core.platform.session.ConsoleStickState
import org.junit.Assert.assertEquals
import org.junit.Test

class ConsoleStickStateTest {
    private data class Sent(val player: Int, val x: Float, val y: Float, val secondary: Boolean)

    private val sent = mutableListOf<Sent>()
    private val sticks = ConsoleStickState()
    private fun update(lx: Int, ly: Int, rx: Int, ry: Int, player: Int = 0) =
        sticks.update(player, lx, ly, rx, ry) { p, x, y, secondary -> sent += Sent(p, x, y, secondary) }

    @Test fun movingOneStickNeverRepeatsTheOther() {
        update(128, 128, 128, 128)
        assertEquals("a new guest gets both positions", 2, sent.size)
        sent.clear()
        update(255, 128, 128, 128)
        update(255, 0, 128, 128)
        assertEquals(listOf(false, false), sent.map { it.secondary })
        sent.clear()
        update(255, 0, 200, 128)
        assertEquals(listOf(true), sent.map { it.secondary })
        sent.clear()
        update(255, 0, 200, 128)
        assertEquals(emptyList<Sent>(), sent)
    }

    @Test fun pushingUpIsPositiveAndPlayersAreIndependent() {
        update(128, 0, 128, 128)
        assertEquals(1f, sent.first().y, 0f)
        sent.clear()
        update(128, 0, 128, 128, player = 1)
        assertEquals(2, sent.size)
        sent.clear()
        sticks.reset()
        update(128, 0, 128, 128)
        assertEquals(2, sent.size)
    }

    @Test fun dolphinSticksMapToTheirOwnAxes() {
        assertEquals(14, DolphinSessionEngine.stickControl(false, "nunchuk", false))
        assertEquals(16, DolphinSessionEngine.stickControl(false, "nunchuk", true))
        assertEquals(33, DolphinSessionEngine.stickControl(true, "nunchuk", false))
        assertEquals(29, DolphinSessionEngine.stickControl(true, "remote", true))
        assertEquals(-1, DolphinSessionEngine.stickControl(true, "remote", false))
        assertEquals(52, DolphinSessionEngine.stickControl(true, "classic", false))
        assertEquals(54, DolphinSessionEngine.stickControl(true, "classic", true))
    }
}
