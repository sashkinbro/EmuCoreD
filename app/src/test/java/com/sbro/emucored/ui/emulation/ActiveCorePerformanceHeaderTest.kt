package com.sbro.emucored.ui.emulation

import com.sbro.emucored.core.platform.ConsolePlatform
import org.junit.Assert.*
import org.junit.Test

class ActiveCorePerformanceHeaderTest {
    @Test fun everyConsoleRunsOnAnEcdCore() {
        ConsolePlatform.entries.forEach { console -> assertEquals("EmuCoreD 0.5 | ECD", performanceCoreHeader("0.5", console)) }
    }

    @Test fun aLiveSessionWinsAndStoppedSessionsNeverKeepAnotherCoreLabel() {
        val sequence = listOf(
            activePerformancePlatform(null, true, false),
            activePerformancePlatform(ConsolePlatform.GBA, false, false),
            activePerformancePlatform(ConsolePlatform.WII, false, false),
            activePerformancePlatform(null, false, true),
            activePerformancePlatform(null, false, false))
        assertEquals(listOf(ConsolePlatform.NDS, ConsolePlatform.GBA, ConsolePlatform.WII, ConsolePlatform.N3DS, null), sequence)
        assertEquals("EmuCoreD 0.5", performanceCoreHeader("0.5", sequence.last()))
        assertEquals(ConsolePlatform.GAMECUBE, activePerformancePlatform(ConsolePlatform.GAMECUBE, false, true))
    }
}
