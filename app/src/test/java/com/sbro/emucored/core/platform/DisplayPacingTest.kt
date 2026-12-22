package com.sbro.emucored.core.platform

import com.sbro.emucored.core.platform.session.DisplayPacing
import com.sbro.emucored.core.platform.session.DisplayRefresh
import org.junit.Assert.assertEquals
import org.junit.Test

class DisplayPacingTest {
    private fun refreshNs(hz: Double) = 1_000_000_000.0 / hz

    @Test fun aConsoleFrameLastsWholeRefreshesWhenTheRatesFit() {
        assertEquals(refreshNs(60.0), DisplayPacing.framePeriodNs(refreshNs(60.0), 59.7275), 1.0)
        assertEquals(refreshNs(60.0), DisplayPacing.framePeriodNs(refreshNs(120.0), 60.0988), 1.0)
        assertEquals(refreshNs(50.0), DisplayPacing.framePeriodNs(refreshNs(50.0), 50.007), 1.0)
    }

    @Test fun otherRatesKeepTheConsoleClock() {
        for (hz in listOf(90.0, 144.0, 165.0)) {
            assertEquals(0.0, DisplayPacing.framePeriodNs(refreshNs(hz), 59.7275), 0.0)
        }
        assertEquals(0.0, DisplayPacing.framePeriodNs(refreshNs(60.0), 50.007), 0.0)
        assertEquals(0.0, DisplayPacing.framePeriodNs(0.0, 60.0), 0.0)
        assertEquals(0.0, DisplayPacing.framePeriodNs(refreshNs(60.0), Double.NaN), 0.0)
    }

    @Test fun phaseIsMeasuredFromTheNearestRefresh() {
        val refresh = DisplayRefresh(1_000_000_000L, 10_000_000.0)
        assertEquals(2_000_000.0, DisplayPacing.phaseNs(1_052_000_000L, refresh), 1.0)
        assertEquals(-3_000_000.0, DisplayPacing.phaseNs(1_047_000_000L, refresh), 1.0)
        assertEquals(1_000_000.0, DisplayPacing.phaseNs(981_000_000L, refresh), 1.0)
    }

    @Test fun manyRefreshesGiveAPreciserPeriodUnlessTheRateChanged() {
        assertEquals(8_333_400.0, DisplayPacing.refinedPeriodNs(0L, 8_333_400L * 60, 8_340_000.0), 1.0)
        assertEquals(0.0, DisplayPacing.refinedPeriodNs(0L, 21_000_000L, 16_000_000.0), 0.0)
        assertEquals(0.0, DisplayPacing.refinedPeriodNs(5L, 5L, 16_000_000.0), 0.0)
    }
}
