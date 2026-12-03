// SPDX-FileCopyrightText: 2026 SBRO
// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.ui.emulation

import androidx.compose.ui.geometry.Rect
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Test

class GuestTouchCoordinateMapperTest {
    @Test
    fun fullScreenMappingPreservesNativeSurfacePixels() {
        val bounds = Rect(0f, 0f, 3200f, 1440f)
        val mapped = mapOverlayTouchToSurface(
            x = 2400f,
            y = 900f,
            phase = GuestTouchPhase.DOWN,
            surfaceBoundsInContainer = bounds,
            surfaceWidth = 3200,
            surfaceHeight = 1440
        )
        assertNotNull(mapped)
        assertEquals(2400f, mapped!!.x, 0.01f)
        assertEquals(900f, mapped.y, 0.01f)
        assertEquals(GuestTouchPhase.DOWN, mapped.phase)
    }

    @Test
    fun swappedCenteredBottomScreenMapsIntoFullSurfaceWidth() {
        val bounds = Rect(0f, 0f, 3200f, 1440f)
        val mapped = mapOverlayTouchToSurface(
            x = 1600f,
            y = 720f,
            phase = GuestTouchPhase.DOWN,
            surfaceBoundsInContainer = bounds,
            surfaceWidth = 3200,
            surfaceHeight = 1440
        )
        assertNotNull(mapped)
        assertEquals(1600f, mapped!!.x, 0.01f)
        assertEquals(720f, mapped.y, 0.01f)
    }

    @Test
    fun cutoutPaddingOffsetRejectsDownOutsideAndTranslatesInside() {
        val bounds = Rect(96f, 0f, 3104f, 1440f)
        val outsideDown = mapOverlayTouchToSurface(
            x = 40f,
            y = 700f,
            phase = GuestTouchPhase.DOWN,
            surfaceBoundsInContainer = bounds,
            surfaceWidth = 3008,
            surfaceHeight = 1440
        )
        assertNull(outsideDown)

        val outsideMove = mapOverlayTouchToSurface(
            x = 40f,
            y = 700f,
            phase = GuestTouchPhase.MOVE,
            surfaceBoundsInContainer = bounds,
            surfaceWidth = 3008,
            surfaceHeight = 1440
        )
        assertNotNull(outsideMove)
        assertEquals(0f, outsideMove!!.x, 0.01f)
        assertEquals(700f, outsideMove.y, 0.01f)

        val insideDown = mapOverlayTouchToSurface(
            x = 1600f,
            y = 720f,
            phase = GuestTouchPhase.DOWN,
            surfaceBoundsInContainer = bounds,
            surfaceWidth = 3008,
            surfaceHeight = 1440
        )
        assertNotNull(insideDown)
        assertEquals(1504f, insideDown!!.x, 0.01f)
        assertEquals(720f, insideDown.y, 0.01f)
    }

    @Test
    fun upPhaseAlwaysProducesReleaseEvenWithoutBounds() {
        val mapped = mapOverlayTouchToSurface(
            x = 0f,
            y = 0f,
            phase = GuestTouchPhase.UP,
            surfaceBoundsInContainer = Rect.Zero,
            surfaceWidth = 0,
            surfaceHeight = 0
        )
        assertNotNull(mapped)
        assertEquals(0f, mapped!!.x, 0f)
        assertEquals(0f, mapped.y, 0f)
        assertEquals(GuestTouchPhase.UP, mapped.phase)
    }
}
