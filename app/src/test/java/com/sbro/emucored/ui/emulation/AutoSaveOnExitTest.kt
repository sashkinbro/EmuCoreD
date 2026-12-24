package com.sbro.emucored.ui.emulation

import com.sbro.emucored.core.RuntimeFailure
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class AutoSaveOnExitTest {
    private val on = EmulationUiState(autoSaveOnExit = true)

    @Test
    fun `works without the timed auto save`() {
        assertTrue(on.copy(autoSaveEnabled = false).shouldAutoSaveOnExit("game", null))
        assertTrue(on.copy(autoSaveEnabled = true).shouldAutoSaveOnExit("game", null))
    }

    @Test
    fun `never when it is off or there is nothing to save`() {
        assertFalse(on.copy(autoSaveOnExit = false, autoSaveEnabled = true).shouldAutoSaveOnExit("game", null))
        assertFalse(on.shouldAutoSaveOnExit(null, null))
        assertFalse(on.shouldAutoSaveOnExit("game", RuntimeFailure("stopped")))
    }
}
