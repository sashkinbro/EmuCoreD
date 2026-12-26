// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.platform.session

import android.content.Context
import android.os.Build
import android.os.PerformanceHintManager
import android.os.Process
import android.util.Log

/**
 * Frame pacing math shared by the Kotlin frame loops. The limits match core/common/android_adpf.h,
 * which the natively threaded cores (GameCube/Wii, 3DS, DS) use.
 */
internal object FrameHintPolicy {
    const val MIN_TARGET_NS = 4_000_000L
    const val MAX_TARGET_NS = 50_000_000L
    const val MIN_ACTUAL_NS = 1_000_000L
    const val MAX_ACTUAL_NS = 100_000_000L
    /** Work this long is a load stall or a lost surface, not a frame. */
    const val MAX_FRAME_WORK_NS = 1_000_000_000L

    fun targetNs(periodNs: Long): Long = periodNs.coerceIn(MIN_TARGET_NS, MAX_TARGET_NS)

    /** The duration to report for [workNs], or 0 when it is not a valid frame sample. */
    fun actualNs(workNs: Long): Long =
        if (workNs !in 1L..MAX_FRAME_WORK_NS) 0L else workNs.coerceIn(MIN_ACTUAL_NS, MAX_ACTUAL_NS)
}

/**
 * Android Dynamic Performance Framework hint session for a frame loop on the calling thread.
 * Without touch input the touch boost ends and some governors (MediaTek in particular) lower
 * clocks until the emulator misses its frame budget; reporting each frame against its target
 * lets the scheduler follow the real workload instead.
 *
 * Confined to one thread. Every call is a no-op below API 31 or when the system has no hint
 * support, and nothing here throws.
 */
internal class FrameHintSession(context: Context?) {
    private val appContext = context?.applicationContext
    private var manager: PerformanceHintManager? = null
    private var managerResolved = false
    private var session: PerformanceHintManager.Session? = null
    private var sessionTid = 0
    private var targetNs = 0L
    private var creationFailed = false

    /** Call on the loop thread after a frame that took [workNs]; [periodNs] is its pacing target. */
    fun frameFinished(workNs: Long, periodNs: Long) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) return
        val actual = FrameHintPolicy.actualNs(workNs)
        val target = FrameHintPolicy.targetNs(periodNs)
        val active = ensureSession(target) ?: return
        runCatching {
            if (target != targetNs) {
                active.updateTargetWorkDuration(target)
                targetNs = target
            }
            if (actual > 0L) active.reportActualWorkDuration(actual)
        }.onFailure { error -> closeAfter(error) }
    }

    /** Close while paused or stopped; the next [frameFinished] opens a new session. */
    fun close() {
        creationFailed = false
        val current = session ?: return
        session = null
        sessionTid = 0
        targetNs = 0L
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) { val _ = runCatching { current.close() } }
        Log.i(TAG, "hint session closed")
    }

    private fun ensureSession(target: Long): PerformanceHintManager.Session? {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) return null
        val tid = Process.myTid()
        session?.let { current -> if (sessionTid == tid) return current else close() }
        if (creationFailed) return null
        val hints = resolveManager() ?: return null
        val created = runCatching { hints.createHintSession(intArrayOf(tid), target) }.getOrNull()
        if (created == null) {
            // Refused or unsupported on this device; do not retry every frame.
            creationFailed = true
            Log.i(TAG, "hint session unavailable")
            return null
        }
        session = created
        sessionTid = tid
        targetNs = target
        Log.i(TAG, "hint session created: tid $tid, target ${"%.2f".format(target / 1e6)} ms")
        return created
    }

    private fun resolveManager(): PerformanceHintManager? {
        if (!managerResolved) {
            managerResolved = true
            manager = runCatching {
                appContext?.getSystemService(PerformanceHintManager::class.java)
            }.getOrNull()
        }
        return manager
    }

    private fun closeAfter(error: Throwable) {
        Log.w(TAG, "hint session failed; closing", error)
        close()
        creationFailed = true
    }

    private companion object {
        const val TAG = "EmuCoreDAdpf"
    }
}
