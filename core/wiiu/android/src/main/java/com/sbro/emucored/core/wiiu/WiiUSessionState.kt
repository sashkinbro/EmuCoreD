// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import java.util.concurrent.TimeUnit
import java.util.concurrent.locks.ReentrantLock
import kotlin.concurrent.withLock

/** EXITED: the game quit by itself and its process still waits for a proper end. */
enum class WiiUPhase { IDLE, STARTING, RUNNING, EXITED, STOPPING, ENDED }

/**
 * Where one session stands. The core's process reports from other threads and may be gone at any moment, so every
 * report is checked against what is possible now: a late one changes nothing.
 */
class WiiUSessionState {
    private val lock = ReentrantLock()
    private val changed = lock.newCondition()
    var phase = WiiUPhase.IDLE
        get() = lock.withLock { field }
        private set
    /** Why the session ended, null after a normal end. */
    var failure: String? = null
        get() = lock.withLock { field }
        private set

    private fun move(to: WiiUPhase, reason: String? = null, vararg from: WiiUPhase): Boolean = lock.withLock {
        if (phase !in from) return false
        phase = to
        failure = reason
        changed.signalAll()
        true
    }

    fun begin(): Boolean = move(WiiUPhase.STARTING, null, WiiUPhase.IDLE)
    /** [error] null: the game runs. */
    fun started(error: String?): Boolean =
        move(if (error == null) WiiUPhase.RUNNING else WiiUPhase.ENDED, error, WiiUPhase.STARTING)
    fun stopRequested(): Boolean = 
        move(WiiUPhase.STOPPING, null, WiiUPhase.STARTING, WiiUPhase.RUNNING, WiiUPhase.EXITED)
    fun stopped(): Boolean = move(WiiUPhase.ENDED, null, WiiUPhase.STOPPING)
    /** The game itself quit. */
    fun exited(): Boolean = move(WiiUPhase.EXITED, null, WiiUPhase.RUNNING)
    fun died(): Boolean = lock.withLock {
        // while stopping, or after the game quit, the end of the process is what comes next anyway
        move(WiiUPhase.ENDED, null, WiiUPhase.STOPPING, WiiUPhase.EXITED) ||
            move(WiiUPhase.ENDED, WiiUErrors.PROCESS_DIED, WiiUPhase.STARTING, WiiUPhase.RUNNING)
    }

    /** False when the time ran out first. */
    fun awaitNot(unwanted: WiiUPhase, timeoutMillis: Long): Boolean = lock.withLock {
        var left = TimeUnit.MILLISECONDS.toNanos(timeoutMillis)
        while (phase == unwanted) {
            if (left <= 0) return false
            left = changed.awaitNanos(left)
        }
        true
    }
}
