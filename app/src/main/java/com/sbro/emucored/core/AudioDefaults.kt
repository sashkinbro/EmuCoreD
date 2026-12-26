// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core

/** Audio defaults used by the Android frontend and sanitized before reaching the core. */
object AudioDefaults {
    const val VOLUME_DEFAULT = 100
    const val VOLUME_MIN = 0
    const val VOLUME_MAX = 100

    // Mixer queue target, matching ECD's StereoResampler cushion: 40 ms by
    // default (ECD's bExtraAudioBuffering doubles it to 80 ms). Larger values
    // absorb more frame-time jitter at the cost of audio latency; the ring is
    // sized so the target can go up to half of it.
    const val OUTPUT_LATENCY_MS_DEFAULT = 40
    const val OUTPUT_LATENCY_MS_MIN = 10
    const val OUTPUT_LATENCY_MS_MAX = 500
    // Do not request the platform's low latency path by default; the smaller
    // device buffer it produces leaves no room for frame-time spikes.
    const val MINIMAL_OUTPUT_LATENCY_DEFAULT = false

    fun coerceVolume(value: Int): Int = value.coerceIn(VOLUME_MIN, VOLUME_MAX)

    fun coerceOutputLatencyMs(value: Int): Int =
        value.coerceIn(OUTPUT_LATENCY_MS_MIN, OUTPUT_LATENCY_MS_MAX)
}
