package com.sbro.emucored.ui.common

import androidx.compose.ui.geometry.Rect
import com.sbro.emucored.ui.common.OverlayDpadDirection.Down
import com.sbro.emucored.ui.common.OverlayDpadDirection.Left
import com.sbro.emucored.ui.common.OverlayDpadDirection.Right
import com.sbro.emucored.ui.common.OverlayDpadDirection.Up
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Test

class DpadSectorsTest {
    private fun button(column: Int, row: Int, dx: Float = 0f) =
        Rect(column * 10f + dx, row * 10f, column * 10f + 10f + dx, row * 10f + 10f)

    /** The DS layout: 10 px arrows with a gap of one arrow between them. */
    private val cross = DpadButtonCross.of(up = button(1, 0), down = button(1, 2), left = button(0, 1), right = button(2, 1))

    @Test fun cornersOfTheDsCrossPressTwoDirections() {
        val pad = requireNotNull(cross)
        assertEquals(setOf(Up, Right), pad.directionsAt(25f, 5f))
        assertEquals(setOf(Up, Left), pad.directionsAt(5f, 5f))
        assertEquals(setOf(Down, Right), pad.directionsAt(25f, 25f))
        assertEquals(setOf(Down, Left), pad.directionsAt(5f, 25f))
    }

    @Test fun everyPointOfAnArrowPressesOnlyThatArrow() {
        val pad = requireNotNull(cross)
        for (x in listOf(12f, 15f, 18f)) {
            assertEquals(setOf(Up), pad.directionsAt(x, 2f))
            assertEquals(setOf(Down), pad.directionsAt(x, 28f))
            assertEquals(setOf(Left), pad.directionsAt(2f, x))
            assertEquals(setOf(Right), pad.directionsAt(28f, x))
        }
    }

    @Test fun rollingAcrossKeepsAPressUntilTheVeryMiddle() {
        val pad = requireNotNull(cross)
        assertEquals(setOf(Right), pad.directionsAt(19f, 15f))
        assertEquals(emptySet<OverlayDpadDirection>(), pad.directionsAt(15f, 15f))
        assertEquals(setOf(Left), pad.directionsAt(11f, 15f))
        assertNull(pad.directionsAt(31f, 15f))
    }

    @Test fun movedArrowsStayOrdinaryButtons() {
        assertNull(DpadButtonCross.of(button(1, 0), button(1, 2), button(0, 1), button(2, 1, dx = 40f)))
        assertNull(DpadButtonCross.of(button(2, 0, dx = 5f), button(1, 2), button(0, 1), button(2, 1)))
        assertNull(DpadButtonCross.of(button(1, 0), button(1, 2), button(0, 1), null))
        assertNotNull(DpadButtonCross.of(button(1, 0, dx = 2f), button(1, 2), button(0, 1), button(2, 1)))
    }

    @Test fun pureDirectionsAndDiagonalsAreEquallyWide() {
        val counts = (0 until 360).map { degree ->
            val angle = Math.toRadians(degree + 0.5)
            DpadSectors.directions(Math.cos(angle).toFloat() * 9f, Math.sin(angle).toFloat() * 9f, 1f)
        }.groupingBy { it }.eachCount()
        assertEquals(8, counts.size)
        counts.values.forEach { assertEquals(45.0, it.toDouble(), 1.0) }
    }
}
