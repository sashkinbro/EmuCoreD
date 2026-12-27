// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.settings

import com.sbro.emucored.data.PerGameSettings
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class GameSettingsDraftTest {
    private val stored = PerGameSettings(gameKey = "/games/a.3ds", gameTitle = "A", gameSerial = null)

    @Test fun everyChangeIsSavedAndNotEverySecondOne() = runBlocking {
        val written = mutableListOf<Int>()
        var draft = GameSettingsDraft(stored)
        assertNull(draft.save { written += it.renderer; it })
        for (renderer in listOf(12, 14, 13)) {
            draft.change(draft.value.copy(renderer = renderer))
            // What was saved comes back to the screen as a new draft with the same values.
            draft = GameSettingsDraft(requireNotNull(draft.save { written += it.renderer; it }))
        }
        assertEquals(listOf(12, 14, 13), written)
    }

    @Test fun aChangeMadeDuringASaveIsKept() = runBlocking {
        val draft = GameSettingsDraft(stored)
        draft.change(stored.copy(renderer = 12))
        assertNull(draft.save { draft.change(it.copy(renderer = 14)); it })
        assertEquals(14, draft.save { it }?.renderer)
    }
}
