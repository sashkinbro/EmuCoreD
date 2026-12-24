// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import com.sbro.emucored.core.platform.CoreId
import com.sbro.emucored.core.platform.session.EngineButton
import java.io.File
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class WiiUSessionEngineTest {
    // Any core will do: these checks never start one.
    private val engine = WiiUSessionEngine(CoreId.entries.first())

    @Test fun everyButtonOfTheAppHasOneOfTheConsole() {
        val absent = EngineButton.entries.filter {
            it in setOf(EngineButton.C, EngineButton.ONE, EngineButton.TWO) || it >= EngineButton.SWING_UP // only on a Wii Remote
        }.toSet()
        assertTrue(absent.all { WiiUSessionEngine.wiiUButton(it) == 0 })
        val console = (EngineButton.entries - absent).associateWith(WiiUSessionEngine::wiiUButton)
        assertEquals(WiiUPad.STICK_L, console[EngineButton.L3])
        assertEquals(WiiUPad.STICK_R, console[EngineButton.R3])
        assertEquals(WiiUPad.MIC, console[EngineButton.MIC])
        assertTrue(console.values.all { it != 0 && it and (it - 1) == 0 })
        assertEquals(WiiUPad.ZL, console[EngineButton.L2])
        assertEquals(console[EngineButton.START], console[EngineButton.PLUS])
    }

    @Test fun withoutAGameEverythingIsRefusedQuietly() = runBlocking {
        engine.setButton(0, EngineButton.A, true)
        engine.setButton(9, EngineButton.A, true)
        assertFalse(engine.setAnalog(9, 0f, 0f, false))
        assertFalse(engine.setAnalog(0, Float.NaN, 0f, false))
        assertFalse(engine.setTouch(1, 1, true))
        assertFalse(engine.setSpeed(2f))
        assertFalse(engine.saveState(File("unused")))
        assertFalse(engine.loadState(File("unused")))
        assertFalse(engine.applyOption("volume", "10"))
        assertFalse(engine.isRunning)
        assertNull(engine.performanceSnapshot(0))
        assertNull(engine.failure)
        engine.pause()
        engine.stop()
    }
}
