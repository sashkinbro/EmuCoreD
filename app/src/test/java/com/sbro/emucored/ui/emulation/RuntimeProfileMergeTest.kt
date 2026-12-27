// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.emulation

import com.sbro.emucored.data.PerGameSettings
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class RuntimeProfileMergeTest {
    private val screen = PerGameSettings(gameKey = "/games/a.nds", gameTitle = "A", providedKeys = emptySet())

    @Test fun theVolumeOnTheGameScreenWinsOverTheStoredOne() {
        val muted = screen.copy(audioMuted = true, audioVolume = 40, providedKeys = setOf("audioMuted", "audioVolume"))
        val saved = keepProfileOverrides(screen.copy(audioMuted = false, audioVolume = 70, providedKeys = setOf("audioVolume")), muted, null, null, null)
        assertFalse(saved.audioMuted)
        assertEquals(70, saved.audioVolume)
        assertEquals(setOf("audioVolume"), saved.providedKeys)
    }

    @Test fun theDelayFromTheGameManagerStays() {
        val stored = screen.copy(audioOutputLatencyMs = 90, providedKeys = setOf("audioOutputLatencyMs"))
        val saved = keepProfileOverrides(screen.copy(audioOutputLatencyMs = 20), stored, null, null, null)
        assertEquals(90, saved.audioOutputLatencyMs)
        assertTrue("audioOutputLatencyMs" in requireNotNull(saved.providedKeys))
    }
}
