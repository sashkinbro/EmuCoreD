// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import android.os.DeadObjectException
import android.view.Surface
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import kotlin.concurrent.thread
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class WiiUSessionTest {
    /** Stands in for the core's process. */
    private class FakeProcess(
        private val startError: String? = "",
        private val answersStop: Boolean = true,
        private val diesAtStart: Boolean = false,
        private val hangsOnClose: Boolean = false
    ) : IWiiUService.Default(), WiiULink {
        lateinit var onDied: () -> Unit
        var callback: IWiiUCallback? = null
        val calls = java.util.Collections.synchronizedList(ArrayList<String>())
        val started = CountDownLatch(1)
        private val dead = CountDownLatch(1)
        val isDead get() = dead.count == 0L
        override val service: IWiiUService get() = this

        fun die() { if (!isDead) { dead.countDown(); onDied() } }
        private fun log(call: String) { if (isDead) throw DeadObjectException(); calls += call }

        override fun start(path: String, extraTitles: Array<String>, keys: Array<String>, values: Array<String>, paused: Boolean, callback: IWiiUCallback) {
            log("start $path ${keys.size}")
            this.callback = callback
            started.countDown()
            if (diesAtStart) die() else if (startError != null) callback.onStarted(startError)
        }
        override fun stop() { log("stop"); if (answersStop) callback!!.onStopped() }
        override fun quickState(path: String, load: Boolean): String { log("state $load"); return path }
        override fun setPaused(paused: Boolean) = log("pause $paused")
        override fun setTvSurface(surface: Surface?, width: Int, height: Int) = log("tv ${surface != null} $width")
        override fun setTvSize(width: Int, height: Int) = log("size $width")
        override fun setOption(key: String, value: String): Int { log("option $key"); return if (key == "resolution") 3 else 0 }
        override fun awaitDeath(timeoutMillis: Long) = dead.await(timeoutMillis, TimeUnit.MILLISECONDS)
        override fun close() { calls += "close"; if (!hangsOnClose) die() }
        override fun kill() { calls += "kill"; die() }
    }

    private class Events : WiiUSession.Listener {
        val ended = ArrayList<String?>()
        var rumble = -1f
        override fun onEnded(failure: String?) { ended += failure }
        override fun onRumble(player: Int, strength: Float) { rumble = strength }
    }

    private val events = Events()
    private val times = WiiUSession.Times(start = 2_000, stop = 100, exit = 100)
    private val launch = WiiULaunch("/games/a.wua", "/data/wiiu")
    private fun session(process: FakeProcess?) =
        WiiUSession({ _, _, onDied -> process?.also { it.onDied = onDied } }, events, times)

    @Test fun `a game starts, pauses and stops`() {
        val process = FakeProcess()
        val session = session(process)
        assertNull(session.start(launch))
        assertTrue(session.isRunning)
        assertEquals("start /games/a.wua ${WiiUOptions.all.size}", process.calls.first())
        session.setPaused(true)
        assertTrue(session.isPaused)
        session.stop()
        assertFalse(session.isRunning)
        assertNull(session.failure)
        assertTrue(process.isDead)
        assertFalse("kill" in process.calls)
        assertTrue(events.ended.isEmpty())
    }

    @Test fun `a failed start gives its reason and leaves no process`() {
        val process = FakeProcess(startError = WiiUErrors.MISSING_DISC_KEY)
        val session = session(process)
        assertEquals(WiiUErrors.MISSING_DISC_KEY, session.start(launch))
        assertFalse(session.isRunning)
        assertTrue(process.isDead)
    }

    @Test fun `a quick save that is refused leaves the game, half a load ends it`() {
        val process = FakeProcess()
        val session = session(process)
        assertEquals("busy", session.quickState("", false))
        assertNull(session.start(launch))
        assertNull(session.quickState("", false))
        assertEquals("other_game", session.quickState("other_game", true))
        assertTrue(session.isRunning)
        assertEquals("failed", session.quickState("failed", true))
        assertFalse(session.isRunning)
        assertEquals(1, events.ended.size)
    }

    @Test fun `no process`() = assertEquals(WiiUErrors.NATIVE_UNAVAILABLE, session(null).start(launch))

    @Test fun `a process that dies during the start fails the start`() =
        assertEquals(WiiUErrors.PROCESS_DIED, session(FakeProcess(diesAtStart = true)).start(launch))

    @Test(timeout = 5_000) fun `a start without an answer ends`() {
        val process = FakeProcess(startError = null)
        val session = WiiUSession({ _, _, onDied -> process.also { it.onDied = onDied } }, events, times.copy(start = 50))
        assertEquals(WiiUErrors.START_TIMEOUT, session.start(launch))
        assertTrue(process.isDead)
    }

    @Test fun `a process that dies during play ends the session once`() {
        val process = FakeProcess()
        val session = session(process)
        session.start(launch)
        process.die()
        assertFalse(session.isRunning)
        assertEquals(WiiUErrors.PROCESS_DIED, session.failure)
        assertEquals(listOf<String?>(WiiUErrors.PROCESS_DIED), events.ended)
        // everything afterwards is harmless
        session.sendPad(0, 1, 0f, 0f, 0f, 0f)
        session.setPaused(true)
        assertFalse(session.setOption("volume", "10"))
        session.stop()
        assertEquals(1, events.ended.size)
        assertEquals(WiiUErrors.PROCESS_DIED, session.failure)
    }

    @Test fun `a call into a dead process counts as its death`() {
        val process = FakeProcess()
        val session = session(process)
        session.start(launch)
        process.onDied = {} // Android has not reported it yet
        process.die()
        assertTrue(session.isRunning)
        session.setPaused(true)
        assertEquals(WiiUErrors.PROCESS_DIED, session.failure)
    }

    @Test(timeout = 5_000) fun `a process that does not answer is ended by force`() {
        val process = FakeProcess(answersStop = false, hangsOnClose = true)
        val session = session(process)
        session.start(launch)
        session.stop()
        assertTrue("kill" in process.calls)
        assertTrue(process.isDead)
        assertNull(session.failure)
    }

    @Test(timeout = 5_000) fun `stop during the start cancels it`() {
        val process = FakeProcess(startError = null)
        val session = session(process)
        var result: String? = null
        val starter = thread { result = session.start(launch) }
        process.started.await()
        session.requestStop()
        starter.join()
        assertEquals(WiiUErrors.START_CANCELLED, result)
        assertTrue(process.isDead)
        assertTrue(events.ended.isEmpty())
    }

    @Test fun `a game that quits by itself still gets a proper stop`() {
        val process = FakeProcess()
        val session = session(process)
        session.start(launch)
        process.callback!!.onEvent(WiiUEvent.GAME_EXITED, 0, 0, "")
        assertFalse(session.isRunning)
        assertEquals(listOf<String?>(null), events.ended)
        session.stop()
        assertTrue("stop" in process.calls)
        assertTrue(process.isDead)
    }

    @Test fun `surfaces wait for the process and resize without being replaced`() {
        val process = FakeProcess()
        val session = session(process)
        val surface = object : Surface(android.graphics.SurfaceTexture(0)) {}
        session.attachTv(surface, 1920, 1080)
        session.start(launch)
        assertEquals("tv true 1920", process.calls.first())
        session.attachTv(surface, 1080, 1920)
        assertEquals("size 1080", process.calls.last())
        session.attachTv(null, 0, 0)
        assertEquals("tv false 0", process.calls.last())
        session.attachTv(surface, 1920, 1080)
        assertEquals("tv true 1920", process.calls.last())
    }

    @Test fun `options that need a new start are not reported as applied`() {
        val session = session(FakeProcess())
        session.start(launch)
        assertTrue(session.setOption("volume", "50"))
        assertFalse(session.setOption("resolution", "2"))
    }

    @Test fun `reports arrive`() {
        val process = FakeProcess()
        val session = session(process)
        session.start(launch)
        process.callback!!.onStats(120, 59.9, 1920, 1080)
        process.callback!!.onEvent(WiiUEvent.RUMBLE, 0, 255, "")
        assertEquals(120L, session.stats.frames)
        assertEquals(1f, events.rumble)
        assertNotNull(process.callback)
    }

    @Test fun `late reports change nothing`() {
        val state = WiiUSessionState()
        assertFalse(state.started(null))
        assertTrue(state.begin())
        assertFalse(state.begin())
        assertTrue(state.stopRequested())
        assertFalse(state.started(null))
        assertTrue(state.died())
        assertNull(state.failure)
        assertFalse(state.died())
        assertFalse(state.exited())
        assertEquals(WiiUPhase.ENDED, state.phase)
    }
}
