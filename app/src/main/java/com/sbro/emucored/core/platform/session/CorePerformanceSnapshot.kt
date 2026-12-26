// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.platform.session

import com.sbro.emucored.core.ds.GuestFrameRateSampler

/** Actual guest throughput. Null fields mean the engine has no measured value yet. */
data class CorePerformanceSnapshot(
    val frames: Long,
    val fps: Double? = null,
    val targetFps: Double? = null,
    val speedPercent: Double? = null,
    val frameTimeMs: Double? = null,
    val width: Int? = null,
    val height: Int? = null,
    val backend: String? = null,
    /** [width] and [height] are what the core really draws; false: the size of the console, before the upscale. */
    val sizeIsRendered: Boolean = false
)

internal class CorePerformanceSampler {
    private var target: Double? = null
    private var sampler = GuestFrameRateSampler(1.0)

    @Synchronized fun reset() { sampler.reset(); target = null }

    @Synchronized fun sample(
        nowMillis: Long, frames: Long, targetFps: Double?, running: Boolean, paused: Boolean
    ): CorePerformanceSnapshot? {
        if (!running || paused) { reset(); return null }
        val actualTarget = targetFps?.takeIf { it.isFinite() && it > 0 }
        if (target != actualTarget) {
            target = actualTarget
            sampler = GuestFrameRateSampler(actualTarget ?: 1.0)
        }
        val value = sampler.sample(nowMillis, frames) ?: return null
        return CorePerformanceSnapshot(frames, value.fps, actualTarget,
            actualTarget?.let { value.speedPercent }, value.frameTimeMs)
    }
}

/** Width and height in one number, the way the cores hand them over. */
internal fun pictureSize(width: Int, height: Int): Long =
    if (width <= 0 || height <= 0) 0L else (width.toLong() shl 32) or height.toLong()
internal fun pictureWidth(size: Long): Int = (size ushr 32).toInt()
internal fun pictureHeight(size: Long): Int = size.toInt()
