// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.platform.session

import com.sbro.emucored.core.NativeApp
import java.util.concurrent.Executors
import java.util.concurrent.ScheduledExecutorService
import java.util.concurrent.TimeUnit

/**
 * Keeps the motors of the running game's controllers going. Cores report only changes, while a
 * vibration on Android is a short pulse, so a motor that stays on is renewed until it stops.
 * Emulation threads only hand the change over; the vibrator service is called from here.
 */
internal class GuestRumble(
    private val worker: ScheduledExecutorService,
    private val vibrate: (player: Int, strength: Float) -> Unit
) {
    // Used on the worker only.
    private val strengths = FloatArray(4)
    private var paused = false
    private var renewing = false

    fun set(player: Int, strength: Float) = worker.execute {
        if (player !in strengths.indices || !strength.isFinite()) return@execute
        val value = strength.coerceIn(0f, 1f)
        if (strengths[player] == value) return@execute
        strengths[player] = value
        if (!paused) vibrate(player, value)
        renew()
    }

    /** One byte of strength per player, the first player lowest. */
    fun setPacked(packed: Long) {
        for (player in 0..3) set(player, ((packed ushr (player * 8)) and 0xFF) / 255f)
    }

    fun setPaused(value: Boolean) = worker.execute {
        if (paused == value) return@execute
        paused = value
        strengths.forEachIndexed { player, strength -> if (strength > 0f) vibrate(player, if (value) 0f else strength) }
        renew()
    }

    fun reset() = worker.execute {
        strengths.forEachIndexed { player, strength -> if (strength > 0f) vibrate(player, 0f) }
        strengths.fill(0f)
        paused = false
    }

    private fun renew() {
        if (renewing || paused || strengths.none { it > 0f }) return
        renewing = true
        worker.schedule({
            renewing = false
            if (!paused) strengths.forEachIndexed { player, strength -> if (strength > 0f) vibrate(player, strength) }
            renew()
        }, RENEW_MS, TimeUnit.MILLISECONDS)
    }

    companion object {
        /** Shorter than GamepadManager's 80 ms pulse, longer than the 40 ms it ignores repeats for. */
        const val RENEW_MS = 60L
        val shared by lazy {
            GuestRumble(Executors.newSingleThreadScheduledExecutor { task ->
                Thread(task, "GuestRumble").apply { isDaemon = true }
            }) { player, strength -> NativeApp.onPadVibration(player, strength, strength) }
        }
    }
}
