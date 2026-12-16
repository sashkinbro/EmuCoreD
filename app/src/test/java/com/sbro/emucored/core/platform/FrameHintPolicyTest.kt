package com.sbro.emucored.core.platform

import com.sbro.emucored.core.platform.session.FrameHintPolicy
import com.sbro.emucored.core.platform.session.FrameHintSession
import org.junit.Assert.assertEquals
import org.junit.Test

class FrameHintPolicyTest {
    @Test fun targetFollowsTheFramePeriodWithinTheSchedulerRange() {
        assertEquals(16_639_000L, FrameHintPolicy.targetNs(16_639_000L))
        // 4x fast-forward on a 60 Hz core stays at the 250 Hz floor.
        assertEquals(FrameHintPolicy.MIN_TARGET_NS, FrameHintPolicy.targetNs(4_166_666L / 2))
        // Quarter speed is capped at the 20 Hz ceiling.
        assertEquals(FrameHintPolicy.MAX_TARGET_NS, FrameHintPolicy.targetNs(66_666_666L))
    }

    @Test fun intervalNeedsAPreviousFrameAndIgnoresPauseSizedGaps() {
        assertEquals(0L, FrameHintPolicy.interval(0L, 1_000_000_000L))
        assertEquals(0L, FrameHintPolicy.interval(5_000L, 5_000L))
        assertEquals(0L, FrameHintPolicy.interval(5_000L, 4_000L))
        assertEquals(16_700_000L, FrameHintPolicy.interval(100_000_000L, 116_700_000L))
        assertEquals(0L, FrameHintPolicy.interval(1L, 1L + FrameHintPolicy.MAX_FRAME_GAP_NS + 1))
    }

    @Test fun reportedDurationsAreClampedToWhatTheSchedulerAccepts() {
        assertEquals(FrameHintPolicy.MIN_ACTUAL_NS, FrameHintPolicy.actualNs(10_000L))
        assertEquals(33_000_000L, FrameHintPolicy.actualNs(33_000_000L))
        assertEquals(FrameHintPolicy.MAX_ACTUAL_NS, FrameHintPolicy.actualNs(900_000_000L))
    }

    @Test fun sessionIsANoOpWithoutHintSupport() {
        // JVM tests report SDK 0, like a device below Android 12: nothing may throw.
        val hints = FrameHintSession(null)
        hints.frameStarted(1_000L, 16_666_667L)
        hints.frameStarted(16_667_667L, 16_666_667L)
        hints.close()
        hints.close()
    }
}
