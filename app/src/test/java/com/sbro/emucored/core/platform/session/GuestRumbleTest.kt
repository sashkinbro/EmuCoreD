package com.sbro.emucored.core.platform.session

import java.util.concurrent.ScheduledThreadPoolExecutor
import java.util.concurrent.TimeUnit
import org.junit.Assert.*
import org.junit.Test

class GuestRumbleTest {
    private val events = java.util.Collections.synchronizedList(mutableListOf<Pair<Int, Float>>())
    private val worker = ScheduledThreadPoolExecutor(1)
    private val rumble = GuestRumble(worker) { player, strength -> events += player to strength }
    // The limit only ends a hang: a busy computer may need seconds to start the worker.
    private fun settle(ms: Long = 0) { if (ms > 0) Thread.sleep(ms); worker.submit {}.get(30, TimeUnit.SECONDS) }

    @Test fun aRunningMotorIsRenewedUntilItStops() {
        rumble.set(0, 1f); rumble.set(0, 1f); settle()
        assertEquals(listOf(0 to 1f), events.toList())
        settle(GuestRumble.RENEW_MS * 4)
        assertTrue("one pulse is shorter than the motor runs", events.size >= 3)
        rumble.set(0, 0f); settle()
        assertEquals(0 to 0f, events.last())
        val stopped = events.size
        settle(GuestRumble.RENEW_MS * 3)
        assertEquals(stopped, events.size)
    }

    @Test fun pauseSilencesAndResumeContinues() {
        rumble.set(2, 0.5f); rumble.setPaused(true); settle()
        assertEquals(listOf(2 to 0.5f, 2 to 0f), events.toList())
        settle(GuestRumble.RENEW_MS * 2)
        assertEquals(2, events.size)
        rumble.setPaused(false); settle()
        assertEquals(2 to 0.5f, events[2])
        rumble.reset(); settle()
        assertEquals(2 to 0f, events.last())
    }

    @Test fun packedStrengthsBelongToTheirPlayers() {
        rumble.setPacked(0xFFL or (0xFFL shl 24)); settle()
        assertEquals(setOf(0 to 1f, 3 to 1f), events.toSet())
        rumble.set(9, 1f); rumble.set(1, Float.NaN); settle()
        assertTrue(events.none { it.first == 9 || it.first == 1 })
    }
}
