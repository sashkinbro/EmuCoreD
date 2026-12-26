// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.platform.session

import java.util.concurrent.atomic.AtomicIntegerArray
import java.util.concurrent.atomic.AtomicLongArray

/** The newest position of each stick on its way to the core thread; the ones it did not get to are skipped. */
internal class LatestStickPosition(slots: Int = 8) {
    private val positions = AtomicLongArray(slots)
    private val waiting = AtomicIntegerArray(slots)

    /** True when the core thread has to be told; false when it has yet to come for the previous one. */
    fun put(slot: Int, x: Float, y: Float): Boolean {
        positions.set(slot, (x.toRawBits().toLong() shl 32) or (y.toRawBits().toLong() and 0xFFFFFFFFL))
        return waiting.compareAndSet(slot, 0, 1)
    }

    inline fun take(slot: Int, action: (Float, Float) -> Unit) {
        // Cleared before reading: a position that arrives in between is told about again, never lost.
        val packed = next(slot)
        action(Float.fromBits((packed ushr 32).toInt()), Float.fromBits(packed.toInt()))
    }

    fun next(slot: Int): Long { waiting.set(slot, 0); return positions.get(slot) }

    fun reset() { for (slot in 0 until waiting.length()) waiting.set(slot, 0) }
}
