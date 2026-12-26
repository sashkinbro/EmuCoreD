// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.data

import com.sbro.emucored.core.platform.CoreCapabilities
import androidx.datastore.preferences.core.MutablePreferences
import androidx.datastore.preferences.core.Preferences
import androidx.datastore.preferences.core.floatPreferencesKey
import androidx.datastore.preferences.core.intPreferencesKey
import kotlin.math.roundToInt

/** DS values never pass through ECD's renderer normalization or resolution limits. */
object DsSettingsPolicy {
    const val RENDERER_SOFTWARE = 13
    const val RENDERER_VULKAN = 14
    const val DEFAULT_RENDERER = RENDERER_VULKAN
    // Native resolution is the default; DS 2D artwork gains little from upscaling.
    const val DEFAULT_UPSCALE_MULTIPLIER = 1f
    const val MAX_UPSCALE_MULTIPLIER = CoreCapabilities.MAX_SCALE
    private val rendererKey = intPreferencesKey("ds_renderer")
    private val upscaleKey = floatPreferencesKey("ds_upscale_multiplier")

    fun normalizeRenderer(value: Int): Int =
        if (value == RENDERER_SOFTWARE || value == RENDERER_VULKAN) value else DEFAULT_RENDERER

    fun normalizeUpscaleMultiplier(value: Float): Float =
        if (value.isFinite()) value.coerceIn(1f, MAX_UPSCALE_MULTIPLIER.toFloat()).roundToInt().toFloat()
        else DEFAULT_UPSCALE_MULTIPLIER

    internal fun readRenderer(prefs: Preferences): Int = normalizeRenderer(prefs[rendererKey] ?: DEFAULT_RENDERER)
    internal fun readUpscaleMultiplier(prefs: Preferences): Float =
        normalizeUpscaleMultiplier(prefs[upscaleKey] ?: DEFAULT_UPSCALE_MULTIPLIER)

    internal fun storeRenderer(prefs: MutablePreferences, value: Int) {
        prefs[rendererKey] = normalizeRenderer(value)
    }

    internal fun storeUpscaleMultiplier(prefs: MutablePreferences, value: Float) {
        prefs[upscaleKey] = normalizeUpscaleMultiplier(value)
    }
}

/** The selected platform's global graphics baseline, before per-game overrides. */
fun SettingsSnapshot.forPlatform(platform: GamePlatform): SettingsSnapshot =
    if (platform == GamePlatform.NDS) copy(
        renderer = DsSettingsPolicy.normalizeRenderer(dsRenderer),
        upscaleMultiplier = DsSettingsPolicy.normalizeUpscaleMultiplier(dsUpscaleMultiplier)
    ) else this
