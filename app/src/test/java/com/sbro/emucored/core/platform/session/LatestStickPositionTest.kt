package com.sbro.emucored.core.platform.session

import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class LatestStickPositionTest {
    @Test fun onlyTheNewestPositionReachesTheCore() {
        val sticks = LatestStickPosition()
        assertTrue(sticks.put(1, 0.25f, -1f))
        assertFalse(sticks.put(1, 0.5f, -0.75f))
        assertTrue("sticks do not wait for each other", sticks.put(2, 1f, 1f))
        val seen = ArrayList<Pair<Float, Float>>()
        sticks.take(1) { x, y -> seen += x to y }
        assertEquals(listOf(0.5f to -0.75f), seen)
        assertTrue("the next move is told again", sticks.put(1, 0f, -0f))
    }

    @Test fun theLastPositionIsNeverLost() {
        repeat(200) {
            val sticks = LatestStickPosition()
            val core = Executors.newSingleThreadExecutor()
            var last = Float.NaN
            for (step in 1..500) if (sticks.put(0, step / 500f, 0f)) core.execute { sticks.take(0) { x, _ -> last = x } }
            core.shutdown()
            assertTrue(core.awaitTermination(10, TimeUnit.SECONDS))
            assertEquals(1f, last, 0f)
        }
    }
}
