// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.platform.session

import android.os.Handler
import android.os.HandlerThread
import android.os.Process
import android.view.Choreographer
import kotlin.math.abs
import kotlin.math.roundToLong

/** One refresh of the display at [timeNs], and how long a refresh takes. */
internal data class DisplayRefresh(val timeNs: Long, val periodNs: Double)

/** Pure math of frames that follow the display, kept apart from Android for the tests. */
internal object DisplayPacing {
    /** The most a console may run away from its own speed; the sound follows, a tenth of a semitone. */
    const val MAX_SPEED_CHANGE = 0.01

    /** How long a console frame lasts in whole refreshes, or 0 when the two rates do not fit. */
    fun framePeriodNs(refreshNs: Double, guestRate: Double): Double {
        if (refreshNs <= 0.0 || !guestRate.isFinite() || guestRate <= 0.0) return 0.0
        val guestNs = 1_000_000_000.0 / guestRate
        val refreshes = (guestNs / refreshNs).roundToLong()
        if (refreshes < 1L) return 0.0
        val period = refreshes * refreshNs
        return if (abs(guestNs / period - 1.0) <= MAX_SPEED_CHANGE) period else 0.0
    }

    /** How far [timeNs] is from the nearest refresh: negative before it, positive after it. */
    fun phaseNs(timeNs: Long, refresh: DisplayRefresh): Double {
        val sinceRefresh = (timeNs - refresh.timeNs).toDouble()
        return sinceRefresh - (sinceRefresh / refresh.periodNs).roundToLong() * refresh.periodNs
    }

    /** The refresh time over many refreshes, from two of them and a rough period; 0 when they do not agree. */
    fun refinedPeriodNs(fromNs: Long, toNs: Long, roughNs: Double): Double {
        if (roughNs <= 0.0 || toNs <= fromNs) return 0.0
        val count = ((toNs - fromNs) / roughNs).roundToLong()
        if (count < 1L) return 0.0
        val refined = (toNs - fromNs).toDouble() / count
        return if (abs(refined / roughNs - 1.0) < 0.002) refined else 0.0
    }
}

/**
 * Tells when the display refreshes. It looks at a few refreshes twice a second and counts on from
 * them, so the console thread needs no callback per frame.
 */
internal class DisplayClock {
    @Volatile var refresh: DisplayRefresh? = null; private set
    private var thread: HandlerThread? = null
    private var handler: Handler? = null

    // Confined to the clock thread.
    private var seen = 0
    private var previousNs = 0L
    private var shortestNs = 0L
    private var baseNs = 0L
    private val callback = Choreographer.FrameCallback { onRefresh(it) }
    private val look = Runnable {
        seen = 0
        shortestNs = Long.MAX_VALUE
        Choreographer.getInstance().postFrameCallback(callback)
    }

    fun start() {
        if (thread != null) return
        val created = HandlerThread("EmuCore-display", Process.THREAD_PRIORITY_DISPLAY).apply { start() }
        thread = created
        handler = Handler(created.looper).also { it.post(look) }
    }

    fun stop() {
        thread?.quit()
        thread = null
        handler = null
        refresh = null
    }

    private fun onRefresh(timeNs: Long) {
        if (seen > 0) shortestNs = minOf(shortestNs, timeNs - previousNs)
        previousNs = timeNs
        if (++seen < SAMPLES) {
            Choreographer.getInstance().postFrameCallback(callback)
            return
        }
        val rough = shortestNs.toDouble()
        val refined = if (baseNs > 0L) DisplayPacing.refinedPeriodNs(baseNs, timeNs, rough) else 0.0
        baseNs = timeNs
        if (thread != null) refresh = DisplayRefresh(timeNs, if (refined > 0.0) refined else rough)
        handler?.postDelayed(look, LOOK_EVERY_MS)
    }

    private companion object {
        const val SAMPLES = 4
        const val LOOK_EVERY_MS = 500L
    }
}
