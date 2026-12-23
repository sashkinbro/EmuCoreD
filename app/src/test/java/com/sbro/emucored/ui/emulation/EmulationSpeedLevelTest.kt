package com.sbro.emucored.ui.emulation

import org.junit.Assert.assertEquals
import org.junit.Test

class EmulationSpeedLevelTest {
    private fun levels(vararg fps: Float, fullRate: Float = 60f, rateKnown: Boolean = true): List<EmulationSpeedLevel> {
        var level = EmulationSpeedLevel.Full
        return fps.map { rate ->
            level = emulationSpeedLevel(rate * 100f / fullRate, rate.takeIf { rateKnown }, level)
            level
        }
    }

    @Test
    fun countsLostFramesAtBothRates() {
        for (rate in listOf(50f, 60f)) {
            assertEquals(EmulationSpeedLevel.Full, levels(rate - 1f, fullRate = rate).last())
            assertEquals(EmulationSpeedLevel.Full, levels(rate - 2.8f, fullRate = rate).last())
            assertEquals(EmulationSpeedLevel.Reduced, levels(rate - 3.2f, fullRate = rate).last())
            assertEquals(EmulationSpeedLevel.Reduced, levels(rate - 4.8f, fullRate = rate).last())
            assertEquals(EmulationSpeedLevel.Low, levels(rate - 5.2f, fullRate = rate).last())
            assertEquals(EmulationSpeedLevel.Full, levels(rate + 1f, fullRate = rate).last())
            assertEquals(EmulationSpeedLevel.Turbo, levels(rate * 2f, fullRate = rate).last())
        }
    }

    @Test
    fun aGameAtHalfItsConsoleRateIsAtFullSpeed() {
        // The 3DS and DS report the speed only: a 30 fps game at 100 percent is not slow.
        assertEquals(EmulationSpeedLevel.Full, emulationSpeedLevel(100f, null, EmulationSpeedLevel.Full))
        assertEquals(EmulationSpeedLevel.Low, levels(50f, rateKnown = false).last())
    }

    @Test
    fun doesNotFlickerAroundALimit() {
        assertEquals(
            listOf(EmulationSpeedLevel.Reduced, EmulationSpeedLevel.Reduced, EmulationSpeedLevel.Reduced, EmulationSpeedLevel.Full),
            levels(56.8f, 57.2f, 57.8f, 58.2f)
        )
        assertEquals(
            listOf(EmulationSpeedLevel.Low, EmulationSpeedLevel.Low, EmulationSpeedLevel.Reduced, EmulationSpeedLevel.Reduced),
            levels(54.8f, 55.8f, 56.2f, 55.2f)
        )
    }

    @Test
    fun anUnknownSpeedKeepsTheLevel() {
        assertEquals(EmulationSpeedLevel.Reduced, emulationSpeedLevel(0f, 57f, EmulationSpeedLevel.Reduced))
    }
}
