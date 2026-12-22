// SPDX-FileCopyrightText: 2026 SBRO
// SPDX-License-Identifier: LicenseRef-EmuCoreD-Proprietary
package com.sbro.emucored.ui.nintendoshell

import com.sbro.emucored.nintendoui.HeldDirection
import com.sbro.emucored.nintendoui.NintendoShellHost
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class NintendoShellInputTest {

    @Test
    fun hatPressReportsOneChangeUntilReleased() {
        val held = HeldDirection()
        assertTrue(held.update(0f, 1f))
        assertEquals(NintendoShellHost.KEY_DOWN, held.direction)
        assertFalse(held.update(0f, 1f))
        assertTrue(held.update(0f, 0f))
        assertEquals(HeldDirection.NONE, held.direction)
    }

    @Test
    fun stickNearTheEdgeDoesNotFlicker() {
        val held = HeldDirection()
        assertFalse(held.update(0.5f, 0f))
        assertTrue(held.update(0.7f, 0f))
        assertFalse(held.update(0.45f, 0f))
        assertFalse(held.update(0.56f, 0f))
        assertEquals(NintendoShellHost.KEY_RIGHT, held.direction)
        assertTrue(held.update(0.3f, 0f))
    }

    @Test
    fun strongerAxisWinsAndTurningChangesDirection() {
        val held = HeldDirection()
        assertTrue(held.update(-0.9f, 0.4f))
        assertEquals(NintendoShellHost.KEY_LEFT, held.direction)
        assertTrue(held.update(-0.4f, -0.9f))
        assertEquals(NintendoShellHost.KEY_UP, held.direction)
        held.release()
        assertEquals(HeldDirection.NONE, held.direction)
    }

    @Test
    fun bigGamesAreShownInGigabytes() {
        assertEquals("0 B", formatByteSize(0))
        assertEquals("512.00 MB", formatByteSize(512L * 1024 * 1024))
        assertEquals("1.34 GB", formatByteSize(1_438_368_956L))
        assertEquals("4.00 GB", formatByteSize(4L * 1024 * 1024 * 1024))
    }
}
