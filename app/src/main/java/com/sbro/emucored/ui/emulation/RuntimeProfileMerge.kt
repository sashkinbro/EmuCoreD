// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.emulation

import com.sbro.emucored.data.CustomTouchControlLibrary
import com.sbro.emucored.data.PER_GAME_CUSTOM_TOUCH_CONTROLS_KEY
import com.sbro.emucored.data.PER_GAME_TOUCH_CONTROLS_LAYOUT_KEY
import com.sbro.emucored.data.PerGameSettings
import com.sbro.emucored.data.TouchControlsLayoutProfile

/** What only the game manager changes. The volume and the mute are on the game screen too, which has the newer ones. */
private val PER_GAME_AUDIO_KEYS = setOf(
    "audioOutputLatencyMs",
    "audioMinimalOutputLatency"
)

/** [runtimeProfile] with everything the game's saved profile holds that the game screen does not. */
internal fun keepProfileOverrides(
    runtimeProfile: PerGameSettings,
    existingProfile: PerGameSettings?,
    currentLayout: TouchControlsLayoutProfile?,
    currentControls: CustomTouchControlLibrary?,
    shaderChainUpdate: ShaderChainUpdate?
): PerGameSettings {
    val touchControlsLayout = existingProfile?.touchControlsLayout ?: currentLayout
    val customTouchControls = existingProfile?.customTouchControls ?: currentControls
    val visualStyleOverride = existingProfile?.touchControlVisualStyle
        ?: runtimeProfile.touchControlVisualStyle
    val pressEffectOverride = existingProfile?.touchControlPressEffect
        ?: runtimeProfile.touchControlPressEffect
    val visualOverrideKeys = buildSet {
        if (visualStyleOverride != null) add("touchControlVisualStyle")
        if (pressEffectOverride != null) add("touchControlPressEffect")
    }
    val audioOverrideKeys = existingProfile?.let { profile ->
        if (profile.providedKeys == null) {
            PER_GAME_AUDIO_KEYS
        } else {
            profile.providedKeys.intersect(PER_GAME_AUDIO_KEYS)
        }
    }.orEmpty()
    // Shader fields are absent from EmulationUiState, so an unrelated
    // in-game change preserves the stored selection. A shader action
    // passes its new override explicitly and claims the matching keys.
    val shaderProvidedKeys = setOf("shaderChainOverrideEnabled", "shaderChainPreset")
    val resolvedShaderOverrideEnabled = if (shaderChainUpdate != null) {
        shaderChainUpdate.overrideEnabled
    } else {
        existingProfile?.shaderChainOverrideEnabled
    }
    val resolvedShaderPreset = if (shaderChainUpdate != null) {
        shaderChainUpdate.preset
    } else {
        existingProfile?.shaderChainPreset.orEmpty()
    }
    val providedKeys = when {
        runtimeProfile.providedKeys == null -> null
        else -> buildSet<String> {
            addAll(runtimeProfile.providedKeys)
            addAll(visualOverrideKeys)
            addAll(audioOverrideKeys)
            if (existingProfile?.swapScreens != null) add("swapScreens")
            if (existingProfile?.dsSwapScreens != null) add("dsSwapScreens")
            if (existingProfile?.keyboardMouse != null) add("keyboardMouse")
            if (touchControlsLayout != null) add(PER_GAME_TOUCH_CONTROLS_LAYOUT_KEY)
            if (customTouchControls != null) add(PER_GAME_CUSTOM_TOUCH_CONTROLS_KEY)
            if (existingProfile?.interfaceSettings != null) add("interfaceSettings")
            if (shaderChainUpdate != null) {
                removeAll(shaderProvidedKeys)
                if (shaderChainUpdate.overrideEnabled != null) addAll(shaderProvidedKeys)
            }
        }
    }
    return runtimeProfile.copy(
            swapScreens = existingProfile?.swapScreens,
            dsSwapScreens = existingProfile?.dsSwapScreens,
            keyboardMouse = existingProfile?.keyboardMouse,
            touchControlsLayout = touchControlsLayout,
            customTouchControls = customTouchControls,
            touchControlVisualStyle = visualStyleOverride,
            touchControlPressEffect = pressEffectOverride,
            coreOptions = existingProfile?.coreOptions ?: runtimeProfile.coreOptions,
            interfaceSettings = existingProfile?.interfaceSettings,
            mediatekAngleOpenGl = existingProfile?.mediatekAngleOpenGl ?: runtimeProfile.mediatekAngleOpenGl,
            shaderChainOverrideEnabled = resolvedShaderOverrideEnabled,
            shaderChainPreset = resolvedShaderPreset,
            audioOutputLatencyMs = if ("audioOutputLatencyMs" in audioOverrideKeys) {
                existingProfile?.audioOutputLatencyMs ?: runtimeProfile.audioOutputLatencyMs
            } else {
                runtimeProfile.audioOutputLatencyMs
            },
            audioMinimalOutputLatency = if ("audioMinimalOutputLatency" in audioOverrideKeys) {
                existingProfile?.audioMinimalOutputLatency ?: runtimeProfile.audioMinimalOutputLatency
            } else {
                runtimeProfile.audioMinimalOutputLatency
            },
            providedKeys = providedKeys
        )
}
