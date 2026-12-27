// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common

import androidx.annotation.StringRes
import androidx.compose.runtime.Composable
import androidx.compose.ui.res.stringResource
import com.sbro.emucored.R
import com.sbro.emucored.core.GamepadManager
import com.sbro.emucored.core.platform.ConsolePlatform

@StringRes
fun gamepadActionLabelRes(actionId: String): Int = when (actionId) {
    "b" -> R.string.settings_gamepad_action_b
    "a" -> R.string.settings_gamepad_action_a
    "y" -> R.string.settings_gamepad_action_y
    "x" -> R.string.settings_gamepad_action_x
    "l" -> R.string.settings_gamepad_action_l
    "r" -> R.string.settings_gamepad_action_r
    "zl" -> R.string.settings_gamepad_action_zl
    "zr" -> R.string.settings_gamepad_action_zr
    "home" -> R.string.settings_gamepad_action_home
    "touch" -> R.string.settings_gamepad_action_touch
    "l3" -> R.string.settings_gamepad_action_l3
    "r3" -> R.string.settings_gamepad_action_r3
    "mic" -> R.string.ds_blow
    "select" -> R.string.settings_gamepad_action_select
    "start" -> R.string.settings_gamepad_action_start
    "left_input_toggle" -> R.string.settings_gamepad_action_left_input_toggle
    GamepadManager.ACTION_QUICK_SAVE -> R.string.emulation_quick_save
    GamepadManager.ACTION_OPEN_GUIDE -> R.string.guide_open
    GamepadManager.ACTION_QUICK_LOAD -> R.string.save_manager_load_action
    GamepadManager.ACTION_TOGGLE_SECOND_SCREEN -> R.string.emulation_second_screen
    GamepadManager.ACTION_SWAP_SCREENS -> R.string.settings_second_screen_swap_now
    GamepadManager.ACTION_FAST_FORWARD -> R.string.emulation_fast_forward
    GamepadManager.ACTION_REWIND -> R.string.emulation_rewind
    "walk" -> R.string.controls_action_walk
    "dpad_up" -> R.string.settings_gamepad_action_dpad_up
    "dpad_down" -> R.string.settings_gamepad_action_dpad_down
    "dpad_left" -> R.string.settings_gamepad_action_dpad_left
    "dpad_right" -> R.string.settings_gamepad_action_dpad_right
    "left_stick_up" -> R.string.settings_gamepad_action_left_stick_up
    "left_stick_down" -> R.string.settings_gamepad_action_left_stick_down
    "left_stick_left" -> R.string.settings_gamepad_action_left_stick_left
    "left_stick_right" -> R.string.settings_gamepad_action_left_stick_right
    "right_stick_up" -> R.string.settings_gamepad_action_right_stick_up
    "right_stick_down" -> R.string.settings_gamepad_action_right_stick_down
    "right_stick_left" -> R.string.settings_gamepad_action_right_stick_left
    "right_stick_right" -> R.string.settings_gamepad_action_right_stick_right
    else -> R.string.settings_gamepad_section
}

@Composable
fun gamepadActionLabel(actionId: String): String = stringResource(gamepadActionLabelRes(actionId))

/** What an input does on this console, for mapping lists. */
@Composable
fun consoleInputLabel(policy: ConsoleOverlayPolicy, actionId: String): String =
    if (policy.isShake(actionId)) stringResource(R.string.wii_shake)
    else if (policy.isBlow(actionId)) stringResource(R.string.ds_blow)
    else if (policy.platform == ConsolePlatform.WIIU && actionId == GamepadManager.ACTION_TOGGLE_SECOND_SCREEN) "GamePad"
    else if (policy.rightDpad && actionId.startsWith("right_stick_"))
        "${stringResource(R.string.settings_control_label_right_dpad)} ${policy.moveArrow(actionId)}"
    else wiiMoveLabel(policy, actionId) ?: policy.mappingLabel(actionId) ?: gamepadActionLabel(actionId)

/** Moving the Wii Remote or the Nunchuk by a button, or null for anything else. */
@Composable
fun wiiMoveLabel(policy: ConsoleOverlayPolicy, actionId: String): String? = when {
    actionId == "nunchuk_shake" -> "Nunchuk: ${stringResource(R.string.wii_shake)}"
    actionId == "swing_forward" -> "Wii Remote: ${stringResource(R.string.wii_thrust)}"
    actionId.startsWith("swing_") -> "Wii Remote: ${stringResource(R.string.wii_swing)} ${policy.moveArrow(actionId)}"
    actionId.startsWith("tilt_") -> "Wii Remote: ${stringResource(R.string.wii_tilt)} ${policy.moveArrow(actionId)}"
    else -> null
}
