// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import com.sbro.emucored.R

private val OFF_ON = R.string.help_preview_off to R.string.help_preview_on
private val SIDE = PreviewLayout.SideBySide
private val SPLIT = PreviewLayout.Split

private fun side(drawer: PreviewDrawer, labels: Pair<Int, Int>) = CustomPreview(drawer, layout = SIDE, labels = labels)
private fun side(drawer: PreviewDrawer, labelText: PreviewLabelText) = CustomPreview(drawer, layout = SIDE, labelText = labelText)
private fun split(drawer: PreviewDrawer, labels: Pair<Int, Int>) = CustomPreview(drawer, layout = SPLIT, labels = labels)
private fun split(drawer: PreviewDrawer, labelText: PreviewLabelText) = CustomPreview(drawer, layout = SPLIT, labelText = labelText)

/** The name of the network source; it is not translated. */
private const val DSU_UDP = "DSU (UDP)"

/** Help previews for the Nintendo DS and 3DS (ECD) options, the 3DS camera and gyro. */
internal val handheldPreviews: List<Pair<Int, CustomPreview>> = listOf(
    // Screens and layout.
    R.string.legacy_help_3ds_layout_option to side(
        HandheldLayoutDrawer(Hh.L_DEFAULT, Hh.L_LARGE),
        R.string.settings_core_choice_layout_default to R.string.settings_core_choice_layout_large
    ),
    R.string.legacy_help_3ds_swap_screen to side(HandheldLayoutDrawer(Hh.L_LARGE, Hh.L_LARGE, swapAfter = true), OFF_ON),
    R.string.legacy_help_screen_swap to side(HandheldLayoutDrawer(Hh.L_SIDE, Hh.L_SIDE, swapAfter = true, ds = true), OFF_ON),
    R.string.legacy_help_3ds_aspect_ratio to side(
        handheldAspectDrawer,
        R.string.settings_core_choice_aspect_auto to R.string.settings_core_choice_stretch
    ),
    R.string.settings_display_crop_desc to side(HandheldCropDrawer(), PreviewLabelText {
        it.getString(R.string.settings_display_crop_pixels, 0) to it.getString(R.string.settings_display_crop_pixels, 8)
    }),
    R.string.legacy_help_second_screen_width to side(handheldPanelWidthDrawer, previewTexts("30%", "60%")),

    // Rendering.
    R.string.legacy_help_ds_renderer to side(dsRendererDrawer, R.string.settings_renderer_software to R.string.settings_renderer_vulkan),
    R.string.legacy_help_ds_upscale to split(dsUpscaleDrawer, PreviewLabelText {
        it.getString(R.string.settings_upscale_native) to "4x"
    }),
    R.string.legacy_help_3ds_resolution_factor to split(n3dsResolutionDrawer, previewTexts("1x", "3x")),
    R.string.legacy_help_3ds_graphics_api to side(n3dsGraphicsApiDrawer, R.string.settings_renderer_opengl to R.string.settings_renderer_vulkan),
    R.string.settings_help_core_use_hw_shader to side(n3dsHwShaderDrawer, OFF_ON),
    R.string.settings_help_core_use_shader_jit to side(n3dsShaderJitDrawer, OFF_ON),
    R.string.legacy_help_3ds_shaders_accurate_mul to split(n3dsAccurateMulDrawer, OFF_ON),
    R.string.legacy_help_3ds_use_disk_shader_cache to side(n3dsShaderCacheDrawer, OFF_ON),
    R.string.legacy_help_3ds_use_vsync to split(n3dsVsyncDrawer, OFF_ON),
    R.string.legacy_help_3ds_use_skip_duplicate_frames to side(n3dsSkipDuplicatesDrawer, OFF_ON),

    // Textures.
    R.string.legacy_help_3ds_texture_filter to split(n3dsTextureFilterDrawer, PreviewLabelText {
        it.getString(R.string.settings_core_choice_none) to "xBRZ"
    }),
    R.string.settings_help_core_texture_sampling to split(
        n3dsTextureSamplingDrawer,
        R.string.settings_core_choice_nearest to R.string.settings_core_choice_linear
    ),
    R.string.settings_help_core_custom_textures to split(n3dsCustomTexturesDrawer, OFF_ON),
    R.string.settings_help_core_dump_textures to side(n3dsDumpTexturesDrawer, OFF_ON),

    // CPU and system.
    R.string.settings_help_core_use_cpu_jit to side(n3dsCpuJitDrawer, OFF_ON),
    R.string.legacy_help_3ds_cpu_clock_percentage to side(n3dsCpuClockDrawer, previewTexts("100%", "200%")),
    R.string.legacy_help_3ds_is_new_3ds to side(n3dsModelDrawer, OFF_ON),
    R.string.legacy_help_3ds_region_value to side(
        n3dsRegionDrawer,
        R.string.settings_core_choice_auto to R.string.settings_core_choice_region_europe
    ),
    R.string.legacy_help_3ds_apply_region_free_patch to side(n3dsRegionFreeDrawer, OFF_ON),
    R.string.legacy_help_3ds_language to side(
        n3dsLanguageDrawer,
        R.string.settings_core_choice_lang_english to R.string.settings_core_choice_lang_japanese
    ),
    R.string.legacy_help_3ds_use_virtual_sd to side(n3dsVirtualSdDrawer, OFF_ON),

    // Audio.
    R.string.settings_help_core_audio_emulation to side(
        n3dsAudioEmulationDrawer,
        R.string.settings_core_choice_audio_hle to R.string.settings_core_choice_audio_lle
    ),
    R.string.legacy_help_3ds_enable_audio_stretching to side(n3dsAudioStretchDrawer, OFF_ON),
    R.string.legacy_help_3ds_enable_realtime_audio to side(n3dsRealtimeAudioDrawer, OFF_ON),
    R.string.legacy_help_3ds_volume to side(n3dsVolumeDrawer, previewTexts("25%", "100%")),
    R.string.legacy_help_3ds_input_type to side(
        n3dsMicDrawer,
        R.string.settings_core_choice_none to R.string.settings_core_choice_static_noise
    ),

    // Input.
    R.string.legacy_help_3ds_motion_device to side(n3dsMotionSourceDrawer, PreviewLabelText {
        it.getString(R.string.settings_core_choice_emulated) to DSU_UDP
    }),
    R.string.legacy_help_3ds_touch_device to side(n3dsTouchSourceDrawer, PreviewLabelText {
        it.getString(R.string.settings_core_choice_emulation_window) to DSU_UDP
    }),
    R.string.legacy_help_3ds_udp_pad_index to side(n3dsUdpPadDrawer, PreviewLabelText {
        it.getString(R.string.settings_core_choice_pad, 1) to it.getString(R.string.settings_core_choice_pad, 2)
    }),
    R.string.settings_help_gyro_invert_x to side(N3dsGyroInvertDrawer(vertical = false), OFF_ON),
    R.string.settings_help_gyro_invert_y to side(N3dsGyroInvertDrawer(vertical = true), OFF_ON),

    // Camera.
    R.string.settings_help_camera to side(n3dsCameraDrawer, R.string.settings_camera_off to R.string.settings_camera_still_image),
    R.string.legacy_help_camera_flip to side(
        n3dsCameraFlipDrawer,
        R.string.settings_camera_flip_none to R.string.settings_camera_flip_horizontal
    )
)
