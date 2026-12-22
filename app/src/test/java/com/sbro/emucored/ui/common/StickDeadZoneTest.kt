package com.sbro.emucored.ui.common

import androidx.compose.ui.geometry.Offset
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class StickDeadZoneTest {
    @Test
    fun insideTheZoneIsRest() {
        assertEquals(Offset.Zero, radialDeadZone(Offset.Zero, 0f))
        assertEquals(Offset.Zero, radialDeadZone(Offset(0.08f, -0.08f), 0.12f))
    }

    @Test
    fun leavingTheZoneStartsFromZeroAndTheEdgeIsFull() {
        assertTrue(radialDeadZone(Offset(0.13f, 0f), 0.12f).x < 0.02f)
        assertEquals(1f, radialDeadZone(Offset(1f, 0f), 0.12f).x, 1e-4f)
        assertEquals(-1f, radialDeadZone(Offset(0f, -1f), 0.5f).y, 1e-4f)
    }

    @Test
    fun aSlightDiagonalKeepsItsDirection() {
        val value = radialDeadZone(Offset(0.8f, 0.1f), 0.12f)
        assertEquals(0.125f, value.y / value.x, 1e-4f)
    }
}
