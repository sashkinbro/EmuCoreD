// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.settings

import android.widget.Toast
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.FastForward
import androidx.compose.material.icons.rounded.FormatSize
import androidx.compose.material.icons.rounded.Speed
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.lifecycle.viewmodel.compose.viewModel
import com.sbro.emucored.R
import com.sbro.emucored.core.N3dsCoreOptions
import com.sbro.emucored.core.NativeApp
import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.platform.CoreCapabilities
import com.sbro.emucored.core.platform.SettingsCategory
import com.sbro.emucored.data.AppPreferences
import com.sbro.emucored.data.AppPreferences.Companion.FPS_OVERLAY_MODE_DETAILED
import com.sbro.emucored.data.AppPreferences.Companion.FPS_OVERLAY_MODE_SIMPLE
import com.sbro.emucored.data.PerformanceOverlayMetrics
import com.sbro.emucored.ui.common.FadingLazyRow
import com.sbro.emucored.ui.common.NameAndChoices
import com.sbro.emucored.ui.common.TitleWithHelp
import com.sbro.emucored.ui.common.horizontalViewportBleed
import com.sbro.emucored.ui.common.nameFocus
import com.sbro.emucored.ui.common.premiumFilterChipColors
import com.sbro.emucored.ui.common.tvFocusGroup
import com.sbro.emucored.ui.theme.neon.neonChipShape
import com.sbro.emucored.ui.theme.style.FilterChip

internal fun LazyListScope.emulationTab(
    uiState: SettingsUiState,
    platform: ConsolePlatform,
    consoleCoreOptions: Map<String, String>,
    viewModel: SettingsViewModel
) {
    if (platform == ConsolePlatform.WIIU) {
        settingsPart("emulation-keys") {
            SettingsSection(title = stringResource(R.string.wiiu_files_title)) { WiiUKeysSettingsItems() }
        }
    } else if (platform in keyConsoles) {
        settingsPart("emulation-keys") {
            SettingsSection(title = stringResource(R.string.console_keys_section)) { ConsoleKeysSettingsItems(platform) }
        }
    }
    settingsPart("emulation-console") {
        ConsoleCoreOptionsPanel(platform, SettingsCategory.Emulation, consoleCoreOptions,
            onChange = { key, value -> viewModel.setConsoleCoreOption(platform, key, value) })
    }
    settingsPart("emulation-stats") { PerformanceStatsSection(uiState, platform, viewModel) }
    if (CoreCapabilities.forPlatform(platform).supportsN3dsOptions) settingsPart("emulation-cpu") { CoreCpuSection() }
}

@Composable
private fun PerformanceStatsSection(uiState: SettingsUiState, platform: ConsolePlatform, viewModel: SettingsViewModel) {
    val defaults = SettingsDefaults
    val supportsN3dsOptions = CoreCapabilities.forPlatform(platform).supportsN3dsOptions
    SettingsSection(title = stringResource(R.string.emulation_performance_stats)) {
        ToggleItem(
            icon = Icons.Rounded.Speed,
            title = stringResource(R.string.settings_show_fps),
            subtitle = stringResource(R.string.settings_show_fps_desc),
            checked = uiState.showFps,
            onCheckedChange = viewModel::setShowFps,
            helpText = stringResource(R.string.settings_help_show_fps),
            onResetToDefault = { viewModel.setShowFps(defaults.showFps) }
        )
        if (supportsN3dsOptions) {
            ToggleItem(
                icon = Icons.Rounded.FastForward,
                title = stringResource(R.string.settings_frame_limit),
                subtitle = stringResource(R.string.settings_frame_limit_desc),
                checked = uiState.frameLimitEnabled,
                onCheckedChange = viewModel::setFrameLimitEnabled,
                helpText = stringResource(R.string.settings_frame_limit_desc),
                onResetToDefault = { viewModel.setFrameLimitEnabled(defaults.frameLimitEnabled) }
            )
            ChoiceSection(
                title = stringResource(R.string.settings_target_fps),
                options = listOf(
                    0 to stringResource(R.string.settings_aspect_ratio_auto),
                    50 to "50 Hz",
                    60 to "60 Hz"
                ),
                selectedValue = uiState.targetFps,
                onSelect = viewModel::setTargetFps,
                helpText = stringResource(R.string.settings_target_fps_desc),
                onResetToDefault = { viewModel.setTargetFps(defaults.targetFps) }
            )
        }
        ChoiceSection(
            title = stringResource(R.string.settings_fps_overlay_mode),
            options = listOf(
                FPS_OVERLAY_MODE_SIMPLE to stringResource(R.string.settings_fps_overlay_mode_simple),
                FPS_OVERLAY_MODE_DETAILED to stringResource(R.string.settings_fps_overlay_mode_detailed)
            ),
            selectedValue = uiState.fpsOverlayMode,
            onSelect = viewModel::setFpsOverlayMode,
            helpText = stringResource(R.string.settings_help_fps_overlay_mode),
            onResetToDefault = { viewModel.setFpsOverlayMode(defaults.fpsOverlayMode) }
        )
        ChoiceSection(
            title = stringResource(R.string.settings_fps_overlay_position),
            options = fpsOverlayCornerOptions(),
            selectedValue = uiState.fpsOverlayCorner,
            onSelect = viewModel::setFpsOverlayCorner,
            helpText = stringResource(R.string.settings_help_fps_overlay_position),
            onResetToDefault = { viewModel.setFpsOverlayCorner(defaults.fpsOverlayCorner) }
        )
        SliderItem(
            icon = Icons.Rounded.FormatSize,
            title = stringResource(R.string.settings_fps_overlay_scale),
            subtitle = stringResource(R.string.settings_fps_overlay_scale_value, uiState.fpsOverlayScale),
            value = uiState.fpsOverlayScale.toFloat(),
            range = AppPreferences.MIN_FPS_OVERLAY_SCALE.toFloat()..AppPreferences.MAX_FPS_OVERLAY_SCALE.toFloat(),
            steps = 24,
            onValueChange = { viewModel.setFpsOverlayScale(it.toInt()) },
            valueLabel = { "${it.toInt()}%" },
            helpText = stringResource(R.string.settings_help_fps_overlay_scale),
            onResetToDefault = { viewModel.setFpsOverlayScale(defaults.fpsOverlayScale) }
        )
        if (uiState.fpsOverlayMode == FPS_OVERLAY_MODE_DETAILED) {
            BitmaskChoiceSection(
                title = stringResource(R.string.settings_fps_overlay_metrics),
                options = fpsOverlayMetricOptions(),
                selectedMask = uiState.fpsOverlayMetrics,
                onToggle = { metric ->
                    viewModel.setFpsOverlayMetrics(uiState.fpsOverlayMetrics xor metric)
                },
                helpText = stringResource(R.string.settings_help_fps_overlay_metrics),
                onResetToDefault = { viewModel.setFpsOverlayMetrics(defaults.fpsOverlayMetrics) }
            )
        }
    }
}

@Composable
private fun CoreCpuSection() {
    SettingsSection(title = stringResource(R.string.settings_core_cpu)) {
        var coreEmulationVersion by remember { mutableIntStateOf(0) }
        CoreOptionSettingsRows(
            options = remember { N3dsCoreOptions.emulationOptions() },
            version = coreEmulationVersion,
            onValueChange = { key, value ->
                NativeApp.setCoreOption(key, value)
                coreEmulationVersion++
            }
        )
    }
}

@Composable
private fun fpsOverlayCornerOptions(): List<Pair<Int, String>> = listOf(
    AppPreferences.FPS_OVERLAY_CORNER_TOP_LEFT to stringResource(R.string.settings_fps_overlay_corner_top_left),
    AppPreferences.FPS_OVERLAY_CORNER_TOP_RIGHT to stringResource(R.string.settings_fps_overlay_corner_top_right),
    AppPreferences.FPS_OVERLAY_CORNER_BOTTOM_LEFT to stringResource(R.string.settings_fps_overlay_corner_bottom_left),
    AppPreferences.FPS_OVERLAY_CORNER_BOTTOM_RIGHT to stringResource(R.string.settings_fps_overlay_corner_bottom_right)
)

@Composable
private fun fpsOverlayMetricOptions(): List<Pair<Int, String>> = listOf(
    PerformanceOverlayMetrics.FPS to stringResource(R.string.settings_fps_metric_fps),
    PerformanceOverlayMetrics.SPEED to stringResource(R.string.settings_fps_metric_speed),
    PerformanceOverlayMetrics.RENDERER to stringResource(R.string.settings_fps_metric_renderer),
    PerformanceOverlayMetrics.FRAME_TIME to stringResource(R.string.settings_fps_metric_frame_time),
    PerformanceOverlayMetrics.RESOLUTION to stringResource(R.string.settings_fps_metric_resolution),
    PerformanceOverlayMetrics.HOST_CPU to stringResource(R.string.settings_fps_metric_host_cpu),
    PerformanceOverlayMetrics.AUDIO to stringResource(R.string.settings_fps_metric_audio)
)

@Composable
private fun BitmaskChoiceSection(
    title: String,
    options: List<Pair<Int, String>>,
    selectedMask: Int,
    onToggle: (Int) -> Unit,
    helpText: String? = null,
    onResetToDefault: (() -> Unit)? = null
) {
    val interactionSource = remember { MutableInteractionSource() }
    val context = LocalContext.current
    val resetToast = stringResource(R.string.settings_reset_to_default_toast)
    val horizontalPadding = settingsRowHorizontalPadding()
    val scrollBleed = LocalSettingsHorizontalScrollBleed.current
    val scrollContentPadding = horizontalPadding + scrollBleed
    NameAndChoices(8.dp, Modifier.settingsJumpAnchor(title, inset = 8.dp)) {
        Row(
            modifier = Modifier
                .padding(horizontal = horizontalPadding)
                .nameFocus(helpText)
                .combinedClickable(
                    interactionSource = interactionSource,
                    indication = null,
                    onClick = {},
                    onLongClick = onResetToDefault?.let {
                        {
                            it()
                            Toast.makeText(context, resetToast, Toast.LENGTH_SHORT).show()
                        }
                    }
                ),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            TitleWithHelp(
                text = title,
                helpText = helpText,
                onResetToDefault = onResetToDefault,
                style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Medium),
                color = MaterialTheme.colorScheme.onSurface,
                modifier = Modifier.weight(1f)
            )
        }
        FadingLazyRow(
            modifier = Modifier
                .fillMaxWidth()
                .horizontalViewportBleed(scrollBleed)
                .tvFocusGroup(),
            contentPadding = PaddingValues(horizontal = scrollContentPadding),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            items(options) { (metric, label) ->
                FilterChip(
                    shape = neonChipShape(),
                    selected = PerformanceOverlayMetrics.isEnabled(selectedMask, metric),
                    onClick = { onToggle(metric) },
                    colors = premiumFilterChipColors(),
                    label = { Text(text = label) }
                )
            }
        }
    }
}
