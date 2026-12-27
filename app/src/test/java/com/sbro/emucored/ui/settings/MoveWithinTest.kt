// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.settings

import org.junit.Assert.assertEquals
import org.junit.Test

class MoveWithinTest {
    @Test fun aButtonGroupStaysOnTheScreen() {
        assertEquals(-10f, moveWithin(-50f, 10f, 60f, 100f), 0f)
        assertEquals(40f, moveWithin(50f, 10f, 60f, 100f), 0f)
        assertEquals(5f, moveWithin(5f, 10f, 60f, 100f), 0f)
    }

    /** Buttons spread in landscape are wider than the screen held upright; the editor used to crash there. */
    @Test fun aGroupLargerThanTheScreenDoesNotMove() {
        assertEquals(0f, moveWithin(30f, -20f, 130f, 100f), 0f)
        assertEquals(0f, moveWithin(30f, 0f, 100f, 100f), 0f)
    }

    @Test fun aGroupThatStandsOutsideCanComeBack() {
        assertEquals(20f, moveWithin(20f, -20f, 30f, 100f), 0f)
    }
}
