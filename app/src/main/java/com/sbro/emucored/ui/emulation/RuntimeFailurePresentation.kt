// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later


package com.sbro.emucored.ui.emulation

import androidx.annotation.StringRes
import com.sbro.emucored.R
import com.sbro.emucored.core.RuntimeFailure
import com.sbro.emucored.core.platform.CoreCapabilities

/** False for a core that cannot store the state of a game; the game still saves by itself. */
internal val EmulationUiState.supportsSaveStates: Boolean
    get() = CoreCapabilities.forPlatform(gamePlatform.console).supportsSaveStates

/** What to do about a start or an end the core gave a reason for, or null when only the general text fits. */
@StringRes
internal fun runtimeFailureHint(code: String): Int? = when (code) {
    "wiiu_missing_disc_key" -> R.string.wiiu_error_disc_key
    "wiiu_missing_common_key" -> R.string.wiiu_error_common_key
    "wii_missing_common_key" -> R.string.wii_error_keys
    "n3ds_missing_keys" -> R.string.n3ds_error_keys
    "wiiu_no_ticket" -> R.string.wiiu_error_ticket
    "wiiu_base_files_missing" -> R.string.wiiu_error_base_missing
    "wiiu_vulkan_unavailable", "wiiu_vulkan_unsupported" -> R.string.wiiu_error_vulkan
    "wiiu_process_died", "wiiu_start_timeout", "wiiu_initialization_failed" -> R.string.wiiu_error_stopped
    else -> null
}

internal fun EmulationUiState.shouldAutoSaveOnExit(gamePath: String?, failure: RuntimeFailure?): Boolean =
    supportsSaveStates && autoSaveOnExit && gamePath != null && failure == null

internal fun EmulationUiState.withRuntimeFailure(failure: RuntimeFailure?): EmulationUiState =
    if (failure == null) this else copy(
        runtimeFailure = failure,
        isRunning = false,
        isStarting = false,
        isPaused = false,
        showMenu = false,
        isActionInProgress = false,
        actionLabel = null,
        statusMessage = null,
        toastMessage = null
    )
