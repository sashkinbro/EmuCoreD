package com.sbro.emucored.core.platform

import com.sbro.emucored.core.platform.session.EngineButton
import com.sbro.emucored.core.platform.session.FrameButtonLatch
import org.junit.Assert.assertEquals
import org.junit.Test

class FrameButtonLatchTest {
    private val sent = mutableListOf<Pair<EngineButton, Boolean>>()
    private val latch = FrameButtonLatch { _, button, pressed -> sent += button to pressed }

    @Test fun tapBetweenTwoFramesIsHeldForOneFrame() {
        latch.set(0, EngineButton.A, true)
        latch.set(0, EngineButton.A, false)
        assertEquals(listOf(EngineButton.A to true), sent)
        latch.frameFinished()
        assertEquals(listOf(EngineButton.A to true, EngineButton.A to false), sent)
        latch.frameFinished()
        assertEquals(2, sent.size)
    }

    @Test fun releaseOfAHeldButtonIsImmediate() {
        latch.set(0, EngineButton.TWO, true)
        latch.frameFinished()
        latch.set(0, EngineButton.TWO, false)
        assertEquals(listOf(EngineButton.TWO to true, EngineButton.TWO to false), sent)
    }

    @Test fun pressingAgainCancelsTheWaitingRelease() {
        latch.set(1, EngineButton.B, true)
        latch.set(1, EngineButton.B, false)
        latch.set(1, EngineButton.B, true)
        latch.frameFinished()
        assertEquals("still held", listOf(true, true), sent.map { it.second })
    }
}
