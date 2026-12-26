// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.platform.session

import android.content.Context
import android.os.Process
import java.util.concurrent.Executors
import java.util.concurrent.locks.LockSupport
import kotlin.math.abs
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.ExecutorCoroutineDispatcher
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.asCoroutineDispatcher
import kotlinx.coroutines.cancel
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import kotlinx.coroutines.yield

/** Native fibers and EGL contexts must stay on the thread that created them. */
internal class OwnedCoreThread(
    private val name: String,
    private val runFrame: () -> Boolean,
    private val frameRate: () -> Double,
    private val close: () -> Unit,
    /** Told on the owned lane how much faster than its own rate the console runs to follow the display. */
    private val onPace: (Double) -> Unit = {}
) {
    private val lifecycle = Mutex()
    private var dispatcher: ExecutorCoroutineDispatcher? = null
    private var scope: CoroutineScope? = null
    @Volatile private var frameJob: Job? = null
    @Volatile private var stopping = false
    // Confined to the owned lane. A cancelled launch may never enter its body.
    private var closeRequired = false
    @Volatile var isRunning = false; private set
    @Volatile var isPaused = false; private set
    @Volatile var speed = 1f
    @Volatile var frames = 0L; private set
    /** Enables the ADPF frame hint session; set before [start]. */
    @Volatile var hintContext: Context? = null

    suspend fun start(open: () -> Boolean, startPaused: Boolean): Boolean = lifecycle.withLock {
        if (isRunning) return@withLock false
        stopLocked()
        val lane = Executors.newSingleThreadExecutor { runnable ->
            Thread({
                val _ = runCatching { Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_DISPLAY) }
                runnable.run()
            }, name)
        }.asCoroutineDispatcher()
        dispatcher = lane
        val owner = CoroutineScope(SupervisorJob() + lane)
        scope = owner
        stopping = false
        try {
            val opened = withContext(lane) { closeRequired = true; open() }
            if (!opened || stopping) {
                withContext(NonCancellable + lane) { closeOwned() }
                releaseLane()
                return@withLock false
            }
            frames = 0
            isPaused = startPaused
            isRunning = true
            val hints = FrameHintSession(hintContext)
            val display = if (hintContext != null) DisplayClock() else null
            frameJob = owner.launch {
                try {
                    var nextFrameAt = System.nanoTime()
                    var period = 0L
                    var pace = 1.0
                    while (isActive && !stopping) {
                        if (isPaused) {
                            hints.close()
                            display?.stop()
                            delay(5)
                            nextFrameAt = System.nanoTime()
                            continue
                        }
                        // Input posted while the lane was parked for the last milliseconds must
                        // reach this frame, not the next one.
                        yield()
                        if (isPaused || stopping) continue
                        val workStart = System.nanoTime()
                        if (!runFrame()) break
                        // Only the work counts: the wait below is not load the scheduler has to serve.
                        if (period > 0L) hints.frameFinished(System.nanoTime() - workStart, period)
                        frames++
                        yield()
                        val rate = frameRate().takeIf { it.isFinite() && it > 0 } ?: 60.0
                        // When the display shows a console frame for whole refreshes, follow the
                        // display: every frame then stays on screen equally long.
                        display?.start()
                        val refresh = if (speed == 1f) display?.refresh else null
                        val displayNs = refresh?.let { DisplayPacing.framePeriodNs(it.periodNs, rate) } ?: 0.0
                        val newPace = if (displayNs > 0.0) 1_000_000_000.0 / displayNs / rate else 1.0
                        if (abs(newPace - pace) > PACE_STEP || (newPace == 1.0) != (pace == 1.0)) {
                            pace = newPace
                            onPace(pace)
                        }
                        period = (if (displayNs > 0.0) displayNs else 1_000_000_000.0 / (rate * speed))
                            .toLong().coerceAtLeast(1L)
                        nextFrameAt += period
                        // Start right after a refresh, so that the frame is ready for the next one.
                        if (refresh != null && displayNs > 0.0) {
                            nextFrameAt -= (DisplayPacing.phaseNs(nextFrameAt, refresh) / PHASE_SMOOTHING).toLong()
                        }
                        val now = System.nanoTime()
                        if (now - nextFrameAt > period * 4) nextFrameAt = now
                        // delay() is millisecond-granular and rounds up, which
                        // capped 59.73 Hz cores at ~93%. Sleep most of the
                        // frame cooperatively (so pause/stop commands run), then
                        // park/spin only the final ~2 ms against an absolute
                        // deadline. This keeps 100% speed without stalling the
                        // owned command lane.
                        val remaining = nextFrameAt - System.nanoTime()
                        val sleepMs = remaining / 1_000_000L - 2L
                        if (sleepMs > 0L) delay(sleepMs)
                        while (nextFrameAt > System.nanoTime() && isActive && !stopping) {
                            val wait = nextFrameAt - System.nanoTime()
                            if (wait <= 0L) break
                            LockSupport.parkNanos(wait)
                        }
                    }
                } finally {
                    hints.close()
                    display?.stop()
                    closeOwned()
                    isRunning = false
                    isPaused = false
                }
            }
            true
        } catch (error: Throwable) {
            // Open may allocate native resources before returning or throwing.
            if (frameJob == null) withContext(NonCancellable + lane) { closeOwned() }
            releaseLane()
            if (error is CancellationException) throw error
            false
        }
    }

    suspend fun <T> call(unavailable: T, action: () -> T): T = lifecycle.withLock {
        val lane = dispatcher ?: return@withLock unavailable
        if (!isRunning || stopping) return@withLock unavailable
        withContext(lane) {
            if (dispatcher !== lane || !isRunning || stopping) unavailable else action()
        }
    }

    fun post(onComplete: (() -> Unit)? = null, action: () -> Unit): Boolean {
        val lane = dispatcher ?: return false
        val owner = scope ?: return false
        val job = owner.launch {
            if (dispatcher === lane && isRunning && !stopping) action()
        }
        if (onComplete != null) {
            job.invokeOnCompletion { onComplete() }
        }
        return true
    }

    suspend fun pause(action: () -> Unit) = call(Unit) { isPaused = true; action() }
    suspend fun resume(action: () -> Unit) = call(Unit) { action(); isPaused = false }
    fun requestStop() { stopping = true; frameJob?.cancel() }
    suspend fun stop() = lifecycle.withLock { stopLocked() }

    private suspend fun stopLocked() = withContext(NonCancellable) {
        requestStop()
        frameJob?.cancelAndJoin()
        frameJob = null
        dispatcher?.let { lane -> withContext(lane) { closeOwned() } }
        isRunning = false
        isPaused = false
        releaseLane()
    }

    private fun closeOwned() {
        if (!closeRequired) return
        closeRequired = false
        val _ = runCatching(close)
    }

    private fun releaseLane() {
        scope?.cancel()
        scope = null
        dispatcher?.close()
        dispatcher = null
    }

    private companion object {
        /** Smaller changes of pace are noise of the measurement. */
        const val PACE_STEP = 0.0002
        const val PHASE_SMOOTHING = 8.0
    }
}
