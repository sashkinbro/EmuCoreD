// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.data

internal fun PerGameSettings.resolveAgainst(defaultProfile: PerGameSettings): PerGameSettings {
    // Interface overrides are always sparse, whatever the profile's own providedKeys say.
    val effectiveInterface = interfaceSettings
        ?.resolveAgainst(defaultProfile.interfaceSettings ?: PerGameInterfaceSettings())
        ?: defaultProfile.interfaceSettings
    val keys = providedKeys ?: return copy(interfaceSettings = effectiveInterface, providedKeys = null)
    fun <T> pick(key: String, current: T, fallback: T): T = if (key in keys) current else fallback
    return defaultProfile.copy(
        interfaceSettings = effectiveInterface,
        gameKey = gameKey,
        gameTitle = gameTitle,
        gameSerial = gameSerial,
        gamePlatform = gamePlatform ?: defaultProfile.gamePlatform,
        keyboardMouse = pick("keyboardMouse", keyboardMouse, defaultProfile.keyboardMouse),
        renderer = pick("renderer", renderer, defaultProfile.renderer),
        mediatekAngleOpenGl = pick("mediatekAngleOpenGl", mediatekAngleOpenGl, defaultProfile.mediatekAngleOpenGl),
        upscaleMultiplier = pick("upscaleMultiplier", upscaleMultiplier, defaultProfile.upscaleMultiplier),
        aspectRatio = pick("aspectRatio", aspectRatio, defaultProfile.aspectRatio),
        swapScreens = pick("swapScreens", swapScreens, defaultProfile.swapScreens),
        dsSwapScreens = pick("dsSwapScreens", dsSwapScreens, defaultProfile.dsSwapScreens),
        coreOptions = pick("coreOptions", coreOptions, defaultProfile.coreOptions),
        displayCrop = pick("displayCrop", displayCrop, defaultProfile.displayCrop),
        showFps = pick("showFps", showFps, defaultProfile.showFps),
        fpsOverlayMode = pick("fpsOverlayMode", fpsOverlayMode, defaultProfile.fpsOverlayMode),
        racingMode = pick("racingMode", racingMode, defaultProfile.racingMode),
        stickyButtons = pick("stickyButtons", stickyButtons, defaultProfile.stickyButtons),
        touchscreenLeftStick = pick("touchscreenLeftStick", touchscreenLeftStick, defaultProfile.touchscreenLeftStick),
        touchscreenLeftStickSensitivity = pick(
            "touchscreenLeftStickSensitivity",
            touchscreenLeftStickSensitivity,
            defaultProfile.touchscreenLeftStickSensitivity
        ),
        touchscreenRightStick = pick("touchscreenRightStick", touchscreenRightStick, defaultProfile.touchscreenRightStick),
        touchscreenRightStickSensitivity = pick(
            "touchscreenRightStickSensitivity",
            touchscreenRightStickSensitivity,
            defaultProfile.touchscreenRightStickSensitivity
        ),
        touchHaptics = pick("touchHaptics", touchHaptics, defaultProfile.touchHaptics),
        touchHapticsPreset = pick("touchHapticsPreset", touchHapticsPreset, defaultProfile.touchHapticsPreset),
        gyroMode = pick("gyroMode", gyroMode, defaultProfile.gyroMode),
        gyroSensitivity = pick("gyroSensitivity", gyroSensitivity, defaultProfile.gyroSensitivity),
        gyroSmoothing = pick("gyroSmoothing", gyroSmoothing, defaultProfile.gyroSmoothing),
        gyroInvertX = pick("gyroInvertX", gyroInvertX, defaultProfile.gyroInvertX),
        gyroInvertY = pick("gyroInvertY", gyroInvertY, defaultProfile.gyroInvertY),
        gamepadRightStickUpToR2 = pick("gamepadRightStickUpToR2", gamepadRightStickUpToR2, defaultProfile.gamepadRightStickUpToR2),
        gamepadRightStickDownToL2 = pick("gamepadRightStickDownToL2", gamepadRightStickDownToL2, defaultProfile.gamepadRightStickDownToL2),
        gamepadButtonHaptics = pick("gamepadButtonHaptics", gamepadButtonHaptics, defaultProfile.gamepadButtonHaptics),
        gamepadStickDeadzone = pick("gamepadStickDeadzone", gamepadStickDeadzone, defaultProfile.gamepadStickDeadzone),
        gamepadLeftStickSensitivity = pick(
            "gamepadLeftStickSensitivity",
            gamepadLeftStickSensitivity,
            defaultProfile.gamepadLeftStickSensitivity
        ),
        gamepadRightStickSensitivity = pick(
            "gamepadRightStickSensitivity",
            gamepadRightStickSensitivity,
            defaultProfile.gamepadRightStickSensitivity
        ),
        gamepadLeftStickNegativeDeadzone = pick(
            "gamepadLeftStickNegativeDeadzone",
            gamepadLeftStickNegativeDeadzone,
            defaultProfile.gamepadLeftStickNegativeDeadzone
        ),
        gamepadRightStickNegativeDeadzone = pick(
            "gamepadRightStickNegativeDeadzone",
            gamepadRightStickNegativeDeadzone,
            defaultProfile.gamepadRightStickNegativeDeadzone
        ),
        gamepadLeftStickAntiDeadzone = pick(
            "gamepadLeftStickAntiDeadzone",
            gamepadLeftStickAntiDeadzone,
            defaultProfile.gamepadLeftStickAntiDeadzone
        ),
        gamepadRightStickAntiDeadzone = pick(
            "gamepadRightStickAntiDeadzone",
            gamepadRightStickAntiDeadzone,
            defaultProfile.gamepadRightStickAntiDeadzone
        ),
        gamepadLeftStickCurve = pick("gamepadLeftStickCurve", gamepadLeftStickCurve, defaultProfile.gamepadLeftStickCurve),
        gamepadRightStickCurve = pick("gamepadRightStickCurve", gamepadRightStickCurve, defaultProfile.gamepadRightStickCurve),
        gamepadBindingsByPad = if ("gamepadBindingsByPad" in keys) {
            gamepadBindingsByPad
        } else {
            defaultProfile.gamepadBindingsByPad
        },
        autoSaveOnExit = pick("autoSaveOnExit", autoSaveOnExit, defaultProfile.autoSaveOnExit),
        autoLoadOnStart = pick("autoLoadOnStart", autoLoadOnStart, defaultProfile.autoLoadOnStart),
        enableCheats = pick("enableCheats", enableCheats, defaultProfile.enableCheats),
        frameSkip = pick("frameSkip", frameSkip, defaultProfile.frameSkip),
        frameLimitEnabled = pick("frameLimitEnabled", frameLimitEnabled, defaultProfile.frameLimitEnabled),
        targetFps = pick("targetFps", targetFps, defaultProfile.targetFps),
        audioVolume = pick("audioVolume", audioVolume, defaultProfile.audioVolume),
        audioMuted = pick("audioMuted", audioMuted, defaultProfile.audioMuted),
        audioOutputLatencyMs = pick("audioOutputLatencyMs", audioOutputLatencyMs, defaultProfile.audioOutputLatencyMs),
        audioMinimalOutputLatency = pick(
            "audioMinimalOutputLatency",
            audioMinimalOutputLatency,
            defaultProfile.audioMinimalOutputLatency
        ),
        shaderChainOverrideEnabled = pick(
            "shaderChainOverrideEnabled",
            shaderChainOverrideEnabled,
            defaultProfile.shaderChainOverrideEnabled
        ),
        shaderChainPreset = pick("shaderChainPreset", shaderChainPreset, defaultProfile.shaderChainPreset),
        touchControlVisualStyle = pick(
            "touchControlVisualStyle",
            touchControlVisualStyle,
            defaultProfile.touchControlVisualStyle
        ),
        touchControlPressEffect = pick(
            "touchControlPressEffect",
            touchControlPressEffect,
            defaultProfile.touchControlPressEffect
        ),
        touchControlsLayout = pick("touchControlsLayout", touchControlsLayout, defaultProfile.touchControlsLayout),
        customTouchControls = pick("customTouchControls", customTouchControls, defaultProfile.customTouchControls)
    )
}

/** Buttons equal to the common ones are not the game's own, so they keep following the common ones. */
internal fun hasOwnGamepadBindings(game: Map<Int, Map<String, Int>>, common: Map<Int, Map<String, Int>>): Boolean =
    game.filterValues { it.isNotEmpty() } != common.filterValues { it.isNotEmpty() }
