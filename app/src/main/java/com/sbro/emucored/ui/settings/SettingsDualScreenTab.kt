// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.settings

import android.view.Display
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Gamepad
import androidx.compose.material.icons.rounded.OndemandVideo
import androidx.compose.material.icons.rounded.Speed
import androidx.compose.material.icons.rounded.TouchApp
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.sbro.emucored.R
import com.sbro.emucored.data.AppPreferences
import com.sbro.emucored.ui.emulation.formatSecondaryDisplaySummary
import com.sbro.emucored.ui.theme.neon.neonShape
import com.sbro.emucored.ui.theme.style.Surface
import kotlin.math.roundToInt
import kotlinx.coroutines.launch

internal fun LazyListScope.dualScreenTab(secondaryDisplay: Display?) {
    settingsPart("dual-status") { SecondDisplayStatusSection(secondaryDisplay) }
    settingsPart("dual-ds") { SecondDisplayDsSection() }
    settingsPart("dual-other") { SecondDisplayOtherSection() }
}

@Composable
private fun SecondDisplayStatusSection(secondaryDisplay: Display?) {
    val displaySummary = secondaryDisplay?.let(::formatSecondaryDisplaySummary)
        ?: stringResource(R.string.settings_external_display_not_connected)
    SettingsSection(title = stringResource(R.string.settings_dual_screen_status_section)) {
        Surface(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp),
            shape = neonShape(18.dp),
            color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.24f),
            border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.62f))
        ) {
            Row(
                modifier = Modifier.padding(horizontal = 14.dp, vertical = 14.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                Box(
                    modifier = Modifier
                        .size(40.dp)
                        .clip(neonShape(12.dp))
                        .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.14f)),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = Icons.Rounded.OndemandVideo,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.primary,
                        modifier = Modifier.size(22.dp)
                    )
                }
                Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                    Text(
                        text = displaySummary,
                        style = MaterialTheme.typography.bodyLarge.copy(fontWeight = FontWeight.SemiBold),
                        color = MaterialTheme.colorScheme.onSurface
                    )
                    Text(
                        text = stringResource(R.string.settings_dual_screen_status_desc),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }
        }
    }
}

@Composable
private fun SecondDisplayDsSection() {
    val context = LocalContext.current
    val preferences = remember(context) { AppPreferences(context) }
    val scope = rememberCoroutineScope()
    val externalDisplayMode by preferences.externalDisplayMode.collectAsState(
        initial = AppPreferences.EXTERNAL_DISPLAY_MODE_AUTO
    )
    SettingsSection(title = stringResource(R.string.settings_dual_screen_ds_section)) {
        ChoiceSection(
            title = stringResource(R.string.settings_external_display),
            options = listOf(
                AppPreferences.EXTERNAL_DISPLAY_MODE_AUTO to stringResource(R.string.settings_external_display_auto),
                AppPreferences.EXTERNAL_DISPLAY_MODE_OFF to stringResource(R.string.settings_external_display_off)
            ),
            selectedValue = externalDisplayMode,
            onSelect = { scope.launch { preferences.setExternalDisplayMode(it) } },
            helpText = stringResource(R.string.settings_external_display_desc),
            onResetToDefault = {
                scope.launch { preferences.setExternalDisplayMode(AppPreferences.EXTERNAL_DISPLAY_MODE_AUTO) }
            }
        )
        SettingsInlineNote(stringResource(R.string.settings_dual_screen_ds_note))
    }
}

@Composable
private fun SecondDisplayOtherSection() {
    val context = LocalContext.current
    val preferences = remember(context) { AppPreferences(context) }
    val scope = rememberCoroutineScope()
    val companionDisplayMode by preferences.companionDisplayMode.collectAsState(
        initial = AppPreferences.COMPANION_DISPLAY_MODE_DASHBOARD
    )
    val companionShowPerformance by preferences.companionShowPerformance.collectAsState(
        initial = true
    )
    val companionTouchpadSensitivity by preferences.companionTouchpadSensitivity.collectAsState(
        initial = AppPreferences.COMPANION_TOUCHPAD_DEFAULT
    )
    val companionDimAfterSeconds by preferences.companionDimAfterSeconds.collectAsState(initial = 0)
    val companionStartOnSecondDisplay by preferences.companionStartOnSecondDisplay.collectAsState(initial = false)
    val companionKeepMainOverlay by preferences.companionKeepMainOverlay.collectAsState(initial = false)
    SettingsSection(title = stringResource(R.string.settings_dual_screen_other_section)) {
        ToggleItem(
            icon = Icons.Rounded.OndemandVideo,
            title = stringResource(R.string.dual_start_on_second),
            subtitle = "",
            checked = companionStartOnSecondDisplay,
            onCheckedChange = { enabled ->
                scope.launch { preferences.setCompanionStartOnSecondDisplay(enabled) }
            },
            helpText = stringResource(R.string.help_dual_start_on_second),
            onResetToDefault = {
                scope.launch { preferences.setCompanionStartOnSecondDisplay(false) }
            }
        )
        ChoiceSection(
            title = stringResource(R.string.settings_companion_display_mode),
            options = com.sbro.emucored.ui.emulation.CompanionSettingModes.map { mode ->
                mode to com.sbro.emucored.ui.emulation.companionModeLabel(mode)
            },
            selectedValue = companionDisplayMode,
            onSelect = { scope.launch { preferences.setCompanionDisplayMode(it) } },
            helpText = stringResource(R.string.settings_companion_display_mode_desc),
            onResetToDefault = {
                scope.launch { preferences.setCompanionDisplayMode(AppPreferences.COMPANION_DISPLAY_MODE_DASHBOARD) }
            }
        )
        ToggleItem(
            icon = Icons.Rounded.Speed,
            title = stringResource(R.string.settings_companion_show_performance),
            subtitle = stringResource(R.string.settings_companion_show_performance_desc),
            checked = companionShowPerformance,
            onCheckedChange = { enabled ->
                scope.launch { preferences.setCompanionShowPerformance(enabled) }
            },
            enabled = companionDisplayMode != AppPreferences.COMPANION_DISPLAY_MODE_OFF,
            helpText = stringResource(R.string.settings_companion_show_performance_desc),
            onResetToDefault = {
                scope.launch { preferences.setCompanionShowPerformance(true) }
            }
        )
        ToggleItem(
            icon = Icons.Rounded.Gamepad,
            title = stringResource(R.string.dual_keep_main_overlay),
            subtitle = "",
            checked = companionKeepMainOverlay,
            onCheckedChange = { enabled ->
                scope.launch { preferences.setCompanionKeepMainOverlay(enabled) }
            },
            enabled = companionDisplayMode != AppPreferences.COMPANION_DISPLAY_MODE_OFF,
            helpText = stringResource(R.string.help_dual_keep_main_overlay),
            onResetToDefault = {
                scope.launch { preferences.setCompanionKeepMainOverlay(false) }
            }
        )
        SliderItem(
            icon = Icons.Rounded.TouchApp,
            title = stringResource(R.string.dual_touchpad_sensitivity),
            subtitle = "",
            value = companionTouchpadSensitivity.toFloat(),
            range = AppPreferences.COMPANION_TOUCHPAD_MIN.toFloat()..AppPreferences.COMPANION_TOUCHPAD_MAX.toFloat(),
            steps = (AppPreferences.COMPANION_TOUCHPAD_MAX - AppPreferences.COMPANION_TOUCHPAD_MIN) / 25 - 1,
            onValueChange = { value ->
                scope.launch { preferences.setCompanionTouchpadSensitivity((value / 25f).roundToInt() * 25) }
            },
            valueLabel = { "${((it / 25f).roundToInt() * 25)}%" },
            helpText = stringResource(R.string.help_dual_touchpad_sensitivity),
            onResetToDefault = {
                scope.launch { preferences.setCompanionTouchpadSensitivity(AppPreferences.COMPANION_TOUCHPAD_DEFAULT) }
            }
        )
        ChoiceSection(
            title = stringResource(R.string.dual_dim_after),
            options = AppPreferences.COMPANION_DIM_CHOICES.map { seconds ->
                seconds to if (seconds == 0) {
                    stringResource(R.string.dual_dim_never)
                } else {
                    stringResource(R.string.controls_seconds_value, seconds)
                }
            },
            selectedValue = companionDimAfterSeconds,
            onSelect = { scope.launch { preferences.setCompanionDimAfterSeconds(it) } },
            helpText = stringResource(R.string.help_dual_dim_after),
            onResetToDefault = { scope.launch { preferences.setCompanionDimAfterSeconds(0) } }
        )
        SettingsInlineNote(com.sbro.emucored.ui.emulation.companionModeNote(companionDisplayMode))
    }
}
