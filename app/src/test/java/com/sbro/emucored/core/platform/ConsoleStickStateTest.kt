package com.sbro.emucored.core.platform

import com.sbro.emucored.core.gcwii.EcdGcWiiSessionEngine
import com.sbro.emucored.core.platform.session.ConsoleStickState
import com.sbro.emucored.core.platform.session.ConsoleStickState.Companion.FULL
import org.junit.Assert.assertEquals
import org.junit.Test

class ConsoleStickStateTest {
    private data class Sent(val player: Int, val x: Float, val y: Float, val secondary: Boolean)

    private val sent = mutableListOf<Sent>()
    private val sticks = ConsoleStickState()
    private fun update(lx: Int, ly: Int, rx: Int, ry: Int, player: Int = 0) =
        sticks.update(player, lx, ly, rx, ry) { p, x, y, secondary -> sent += Sent(p, x, y, secondary) }

    @Test fun movingOneStickNeverRepeatsTheOther() {
        update(0, 0, 0, 0)
        assertEquals("a new guest gets both positions", 2, sent.size)
        sent.clear()
        update(FULL, 0, 0, 0)
        update(FULL, -FULL, 0, 0)
        assertEquals(listOf(false, false), sent.map { it.secondary })
        sent.clear()
        update(FULL, -FULL, 18000, 0)
        assertEquals(listOf(true), sent.map { it.secondary })
        sent.clear()
        update(FULL, -FULL, 18000, 0)
        assertEquals(emptyList<Sent>(), sent)
    }

    @Test fun pushingUpIsPositiveAndPlayersAreIndependent() {
        update(0, -FULL, 0, 0)
        assertEquals(1f, sent.first().y, 0f)
        sent.clear()
        update(-FULL, 1, 0, 0)
        assertEquals("both ways reach the same end", -1f, sent.first().x, 0f)
        assertEquals("the smallest step is not lost", -1f / FULL, sent.first().y, 0f)
        update(0, -FULL, 0, 0)
        sent.clear()
        update(0, -FULL, 0, 0, player = 1)
        assertEquals(2, sent.size)
        sent.clear()
        sticks.reset()
        update(0, -FULL, 0, 0)
        assertEquals(2, sent.size)
    }

    @Test fun gcWiiSticksMapToTheirOwnAxes() {
        assertEquals(14, EcdGcWiiSessionEngine.stickControl(false, "nunchuk", false))
        assertEquals(16, EcdGcWiiSessionEngine.stickControl(false, "nunchuk", true))
        assertEquals(33, EcdGcWiiSessionEngine.stickControl(true, "nunchuk", false))
        assertEquals(29, EcdGcWiiSessionEngine.stickControl(true, "remote", true))
        assertEquals(-1, EcdGcWiiSessionEngine.stickControl(true, "remote", false))
        assertEquals(52, EcdGcWiiSessionEngine.stickControl(true, "classic", false))
        assertEquals(54, EcdGcWiiSessionEngine.stickControl(true, "classic", true))
        assertEquals(14, EcdGcWiiSessionEngine.stickControl(true, "gamecube", false))
        assertEquals(16, EcdGcWiiSessionEngine.stickControl(true, "gamecube", true))
    }
}
