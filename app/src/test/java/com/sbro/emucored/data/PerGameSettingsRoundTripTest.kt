// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.data

import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Test

/** The volume, the mute and the sound delay of a game were written to its profile and never read back. */
class PerGameSettingsRoundTripTest {
    private val plain = PerGameSettings(gameKey = "/games/a.3ds", gameTitle = "A", updatedAt = 1)
    private val changed = PerGameSettings(
        gameKey = "/games/b.nds", gameTitle = "B", gameSerial = "NTR-ASME", gamePlatform = GamePlatform.NDS,
        renderer = 13, mediatekAngleOpenGl = true, upscaleMultiplier = 3f, aspectRatio = 2,
        swapScreens = true, dsSwapScreens = true, displayCrop = DisplayCrop(1, 2, 3, 4),
        showFps = true, fpsOverlayMode = AppPreferences.FPS_OVERLAY_MODE_SIMPLE,
        racingMode = true, stickyButtons = setOf("a"),
        touchscreenLeftStick = !plain.touchscreenLeftStick, touchscreenLeftStickSensitivity = plain.touchscreenLeftStickSensitivity + 10,
        touchscreenRightStick = !plain.touchscreenRightStick, touchscreenRightStickSensitivity = plain.touchscreenRightStickSensitivity + 10,
        touchHaptics = true, touchHapticsPreset = AppPreferences.TOUCH_HAPTICS_PRESET_STRONG,
        gyroMode = AppPreferences.GYRO_MODE_STEERING, gyroSensitivity = plain.gyroSensitivity + 10, gyroSmoothing = plain.gyroSmoothing + 10,
        gyroInvertX = true, gyroInvertY = true, gamepadRightStickUpToR2 = true, gamepadRightStickDownToL2 = true, gamepadButtonHaptics = true,
        gamepadStickDeadzone = plain.gamepadStickDeadzone + 1,
        gamepadLeftStickSensitivity = plain.gamepadLeftStickSensitivity + 1, gamepadRightStickSensitivity = plain.gamepadRightStickSensitivity + 2,
        gamepadLeftStickNegativeDeadzone = plain.gamepadLeftStickNegativeDeadzone + 1, gamepadRightStickNegativeDeadzone = plain.gamepadRightStickNegativeDeadzone + 2,
        gamepadLeftStickAntiDeadzone = plain.gamepadLeftStickAntiDeadzone + 1, gamepadRightStickAntiDeadzone = plain.gamepadRightStickAntiDeadzone + 2,
        gamepadLeftStickCurve = plain.gamepadLeftStickCurve + 1, gamepadRightStickCurve = plain.gamepadRightStickCurve + 2,
        gamepadBindingsByPad = mapOf(0 to mapOf("cross" to 97)), keyboardMouse = KeyboardMouseSettings(mouseEnabled = false),
        autoSaveOnExit = true, autoLoadOnStart = true, enableCheats = true, frameSkip = 2, frameLimitEnabled = false, targetFps = 30,
        shaderChainOverrideEnabled = true, shaderChainPreset = "crt",
        touchControlVisualStyle = TouchControlVisualStyle.ARCADE, touchControlPressEffect = TouchControlPressEffect.GLOW,
        touchControlsLayout = TouchControlsLayoutProfile(stickScale = 120), customTouchControls = CustomTouchControlLibrary(),
        audioVolume = 40, audioMuted = true, audioOutputLatencyMs = 90, audioMinimalOutputLatency = !plain.audioMinimalOutputLatency,
        coreOptions = mapOf("ds_engine" to "x"), interfaceSettings = PerGameInterfaceSettings(overlayShow = false, providedKeys = setOf("overlayShow")),
        updatedAt = 2
    )

    @Test fun everyValueOfAGameProfileComesBackFromTheFile() {
        val back = JSONObject(changed.toJson().toString()).toPerGameSettings()
        val fields = PerGameSettings::class.java.declaredFields.filter { !it.isSynthetic && it.name != "providedKeys" && it.name != "\$stable" }
        for (field in fields) {
            field.isAccessible = true
            assertNotEquals("${field.name}: give it an unusual value here", field.get(plain), field.get(changed))
            if (field.name == "touchControlsLayout") continue // has tests of its own
            assertEquals(field.name, field.get(changed), field.get(back))
        }
        assertEquals(120, back.touchControlsLayout?.stickScale)
    }
}
