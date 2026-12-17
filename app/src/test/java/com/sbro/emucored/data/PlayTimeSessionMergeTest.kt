package com.sbro.emucored.data

import org.junit.Assert.assertEquals
import org.junit.Test

class PlayTimeSessionMergeTest {
    private fun session(id: String, startedAt: Long, duration: Long = 60_000L) = PlayTimeSession(
        id = id,
        gameKey = "SLUS-1",
        title = "Game",
        startedAt = startedAt,
        endedAt = startedAt + duration,
        durationMs = duration
    )

    @Test
    fun profileSessionsJoinTheDeviceLogNewestFirstWithoutDuplicates() {
        val device = listOf(session("a", 100L), session("b", 300L))
        val profile = listOf(session("b", 300L), session("c", 200L), session("d", 400L))

        val merged = mergeSessionLogs(device, profile)

        assertEquals(listOf("d", "b", "c", "a"), merged.map { it.id })
    }
}
