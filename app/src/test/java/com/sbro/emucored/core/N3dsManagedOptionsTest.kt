// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** What has a control of its own must not come a second time as a core option that changes nothing. */
class N3dsManagedOptionsTest {
    @Test fun optionsWithTheirOwnControlAreNotListedAgain() {
        val listed = (N3dsCoreOptions.graphicsOptions() + N3dsCoreOptions.emulationOptions() +
            N3dsCoreOptions.controlsOptions() + N3dsCoreOptions.audioOptions() +
            N3dsCoreOptions.gameMenuGraphicsOptions()).map { it.key }.toSet()
        listOf("graphics_api", "resolution_factor", "aspect_ratio").forEach { assertFalse(it, it in listed) }
        // These two reach the core from the list.
        assertTrue("layout_option" in listed && "swap_screen" in listed)
    }
}
