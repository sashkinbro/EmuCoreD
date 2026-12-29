// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.settings

import android.net.Uri
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.AutoFixHigh
import androidx.compose.material.icons.rounded.FolderOpen
import androidx.compose.material.icons.rounded.PhotoCamera
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.lifecycle.viewmodel.compose.viewModel
import com.sbro.emucored.R
import com.sbro.emucored.core.CameraSettingsStore
import com.sbro.emucored.core.EmulatorBridge
import com.sbro.emucored.core.N3dsCoreOptions
import com.sbro.emucored.core.NativeApp
import com.sbro.emucored.core.RendererDefaults
import com.sbro.emucored.core.buildUpscaleOptions
import com.sbro.emucored.core.ds.DsSession
import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.platform.CoreCapabilities
import com.sbro.emucored.core.upscaleKeyToMultiplier
import com.sbro.emucored.core.upscaleMultiplierKey
import com.sbro.emucored.data.DisplayCrop
import com.sbro.emucored.data.DsSettingsPolicy
import com.sbro.emucored.ui.emulation.dsScreenLayoutLabel

internal fun LazyListScope.graphicsTab(
    uiState: SettingsUiState,
    platform: ConsolePlatform,
    viewModel: SettingsViewModel,
    actions: SettingsActions,
    tabState: SettingsTabState
) {
    if (platform == ConsolePlatform.NDS) {
        settingsPart("graphics-ds") { DsGraphicsSection(uiState, platform, viewModel, actions) }
    } else if (CoreCapabilities.forPlatform(platform).supportsN3dsOptions) {
        settingsPart("graphics-3ds") { N3dsGraphicsSection(uiState, platform, viewModel, actions) }
        settingsPart("graphics-camera") { CameraSection(tabState) }
    }
}

@Composable
private fun DsGraphicsSection(uiState: SettingsUiState, platform: ConsolePlatform, viewModel: SettingsViewModel, actions: SettingsActions) {
    SettingsSection(title = stringResource(R.string.profile_platform_ds)) {
        val dsLayoutChange by DsSession.layoutChoiceChanges.collectAsState()
        ChoiceSection(
            title = stringResource(R.string.settings_core_label_layout_option),
            options = DsSession.LAYOUT_CHOICES.map { it to stringResource(dsScreenLayoutLabel(it)) },
            selectedValue = remember(dsLayoutChange) { DsSession.layoutChoice() },
            onSelect = DsSession::chooseLayout,
            onResetToDefault = { DsSession.chooseLayout(0) }
        )
        ChoiceSection(
            title = stringResource(R.string.settings_renderer),
            options = listOf(
                13 to stringResource(R.string.settings_renderer_software),
                14 to stringResource(R.string.settings_renderer_vulkan)
            ),
            selectedValue = uiState.dsRenderer,
            onSelect = viewModel::setDsRenderer,
            helpText = stringResource(R.string.legacy_help_ds_renderer),
            onResetToDefault = { viewModel.setDsRenderer(DsSettingsPolicy.DEFAULT_RENDERER) }
        )
        if (actions.onOpenGpuDriver != null && com.sbro.emucored.core.GpuDriverSupport.canUse(
                platform, uiState.dsRenderer == 14,
                remember { com.sbro.emucored.core.GpuDriverSupport.deviceSupported() }
            )) {
            GpuDriverSettingsItem(platform, actions.onOpenGpuDriver)
        }
        if (uiState.dsRenderer == 14) ChoiceSection(
            title = stringResource(R.string.settings_upscale),
            options = buildUpscaleOptions(
                stringResource(R.string.settings_upscale_native),
                DsSettingsPolicy.MAX_UPSCALE_MULTIPLIER
            ),
            selectedValue = upscaleMultiplierKey(uiState.dsUpscaleMultiplier),
            onSelect = { viewModel.setDsUpscaleMultiplier(upscaleKeyToMultiplier(it)) },
            helpText = stringResource(R.string.legacy_help_ds_upscale),
            onResetToDefault = {
                viewModel.setDsUpscaleMultiplier(DsSettingsPolicy.DEFAULT_UPSCALE_MULTIPLIER)
            }
        ) else SettingsInlineNote(stringResource(R.string.settings_ds_software_native_resolution))
    }
}

@Composable
private fun N3dsGraphicsSection(uiState: SettingsUiState, platform: ConsolePlatform, viewModel: SettingsViewModel, actions: SettingsActions) {
    val defaults = SettingsDefaults
    SettingsSection(title = stringResource(R.string.settings_graphics_tab)) {
        ChoiceSection(
            title = stringResource(R.string.settings_renderer),
            options = listOf(
                12 to stringResource(R.string.settings_renderer_opengl),
                14 to stringResource(R.string.settings_renderer_vulkan)
            ),
            selectedValue = RendererDefaults.normalizeAndroidRenderer(uiState.renderer),
            onSelect = viewModel::setRenderer,
            helpText = stringResource(R.string.settings_help_renderer),
            onResetToDefault = { viewModel.setRenderer(defaults.renderer) }
        )
        if (actions.onOpenGpuDriver != null && com.sbro.emucored.core.GpuDriverSupport.canUse(
                platform, uiState.renderer == RendererDefaults.VULKAN,
                remember { com.sbro.emucored.core.GpuDriverSupport.deviceSupported() }
            )) {
            GpuDriverSettingsItem(platform, actions.onOpenGpuDriver)
        }
        ChoiceSection(
            title = stringResource(R.string.settings_aspect_ratio),
            options = listOf(
                1 to stringResource(R.string.settings_aspect_ratio_auto),
                2 to stringResource(R.string.settings_aspect_ratio_43),
                3 to stringResource(R.string.settings_aspect_ratio_169),
                0 to stringResource(R.string.emulation_aspect_stretch)
            ),
            selectedValue = uiState.aspectRatio,
            onSelect = viewModel::setAspectRatio,
            helpText = stringResource(R.string.settings_help_aspect_ratio),
            onResetToDefault = { viewModel.setAspectRatio(defaults.aspectRatio) }
        )
        // Internal resolution is the app-level "Image Quality"
        // setting. Exposing the raw core option here (1x, 2x, ...)
        // duplicated the setting under a different name than the
        // in-game menu / game manager, and persisted a global
        // core-option override that shadowed per-game values.
        ChoiceSection(
            title = stringResource(R.string.settings_upscale),
            options = buildUpscaleOptions(
                stringResource(R.string.settings_upscale_native),
                EmulatorBridge.getMaxUpscaleMultiplier(uiState.renderer)
            ),
            selectedValue = upscaleMultiplierKey(uiState.upscaleMultiplier),
            onSelect = { key ->
                viewModel.setUpscaleMultiplier(upscaleKeyToMultiplier(key))
            },
            helpText = stringResource(R.string.settings_help_upscale),
            onResetToDefault = {
                viewModel.setUpscaleMultiplier(defaults.upscaleMultiplier)
            }
        )
        ChoiceSection(
            title = stringResource(R.string.settings_display_crop),
            options = DisplayCrop.PRESET_PIXELS.map { it to stringResource(R.string.settings_display_crop_pixels, it) },
            selectedValue = uiState.displayCrop.presetPixels,
            onSelect = { viewModel.setDisplayCrop(DisplayCrop.uniform(it)) },
            helpText = stringResource(R.string.settings_display_crop_desc),
            onResetToDefault = { viewModel.setDisplayCrop(defaults.displayCrop) }
        )
        var coreGraphicsVersion by remember { mutableIntStateOf(0) }
        ToggleItem(
            icon = Icons.Rounded.AutoFixHigh,
            title = stringResource(R.string.settings_retroarch_shaders),
            subtitle = stringResource(R.string.settings_retroarch_shaders_desc),
            checked = uiState.shaderChainEnabled,
            onCheckedChange = viewModel::setShaderChainEnabled,
            helpText = stringResource(R.string.settings_help_retroarch_shaders),
            onResetToDefault = { viewModel.setShaderChainEnabled(false) }
        )
        ShaderPresetSelector(
            title = stringResource(R.string.settings_shader_preset),
            presets = uiState.shaderPresets,
            selectedPath = uiState.shaderChainPreset,
            onSelect = viewModel::setShaderChainPreset,
            onRemove = viewModel::removeShaderPresets,
            helpText = stringResource(R.string.settings_help_shader_preset)
        )
        ShaderPackDownloadItem(
            installed = uiState.isShaderPackInstalled,
            busy = uiState.isShaderPackBusy,
            progress = uiState.shaderPackProgress,
            onClick = viewModel::downloadOfficialShaderPack
        )
        SettingsItem(
            icon = Icons.Rounded.FolderOpen,
            label = stringResource(R.string.settings_shader_pack_import),
            value = stringResource(R.string.settings_shader_pack_import_desc),
            onClick = actions.launchShaderPackPicker
        )
        CoreOptionSettingsRows(
            options = remember { N3dsCoreOptions.graphicsOptions() },
            version = coreGraphicsVersion,
            onValueChange = { key, value ->
                NativeApp.setCoreOption(key, value)
                coreGraphicsVersion++
            }
        )
    }
}

@Composable
private fun CameraSection(tabState: SettingsTabState) {
    val context = LocalContext.current
    var cameraSettingsVersion by tabState.cameraSettingsVersion
    SettingsSection(title = stringResource(R.string.settings_camera_section)) {
        val cameraConfigs = remember(cameraSettingsVersion) {
            (0..2).map { slot -> CameraSettingsStore.config(context, slot) }
        }
        (0..2).forEach { slot ->
            val config = cameraConfigs[slot]
            ChoiceSection(
                title = cameraSlotTitle(slot),
                options = listOf(
                    0 to stringResource(R.string.settings_camera_off),
                    1 to stringResource(R.string.settings_camera_still_image)
                ),
                selectedValue = if (config.enabled) 1 else 0,
                onSelect = { value ->
                    CameraSettingsStore.setConfig(
                        context,
                        slot,
                        config.copy(enabled = value == 1)
                    )
                    cameraSettingsVersion++
                },
                helpText = stringResource(R.string.settings_help_camera)
            )
            if (config.enabled) {
                SettingsItem(
                    icon = Icons.Rounded.PhotoCamera,
                    label = stringResource(R.string.settings_camera_image),
                    value = config.imagePath
                        ?.let { Uri.parse(it).lastPathSegment }
                        ?: stringResource(R.string.settings_camera_choose_image),
                    onClick = {
                        tabState.pickCameraImage(slot)
                    }
                )
                ChoiceSection(
                    title = stringResource(R.string.settings_camera_flip),
                    helpText = stringResource(R.string.legacy_help_camera_flip),
                    options = listOf(
                        CameraSettingsStore.FLIP_NONE to stringResource(R.string.settings_camera_flip_none),
                        CameraSettingsStore.FLIP_HORIZONTAL to stringResource(R.string.settings_camera_flip_horizontal),
                        CameraSettingsStore.FLIP_VERTICAL to stringResource(R.string.settings_camera_flip_vertical),
                        CameraSettingsStore.FLIP_REVERSE to stringResource(R.string.settings_camera_flip_reverse)
                    ),
                    selectedValue = config.flip,
                    onSelect = { value ->
                        CameraSettingsStore.setConfig(
                            context,
                            slot,
                            config.copy(flip = value)
                        )
                        cameraSettingsVersion++
                    }
                )
            }
        }
    }
}

@Composable
private fun cameraSlotTitle(slot: Int): String = stringResource(
    when (slot) {
        CameraSettingsStore.SLOT_INNER -> R.string.settings_camera_inner
        CameraSettingsStore.SLOT_OUTER_LEFT -> R.string.settings_camera_outer_left
        else -> R.string.settings_camera_outer_right
    }
)
