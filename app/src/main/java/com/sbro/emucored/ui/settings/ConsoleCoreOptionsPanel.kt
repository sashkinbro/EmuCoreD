// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.settings

import com.sbro.emucored.core.platform.CoreCapabilities
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Tune
import androidx.compose.runtime.Composable
import androidx.compose.ui.res.stringResource
import com.sbro.emucored.R
import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.platform.CoreOptionDefinition
import com.sbro.emucored.core.platform.CoreOptionSchema
import com.sbro.emucored.core.platform.SettingsCategory
import kotlin.math.roundToInt

/** Shared rows for global settings, game profiles, and the running game's menu, which has its own headings. */
@Composable
fun ConsoleCoreOptionsPanel(
    platform: ConsolePlatform,
    category: SettingsCategory,
    values: Map<String, String>,
    onChange: (key: String, value: String) -> Unit,
    onReset: ((key: String) -> Unit)? = null,
    card: Boolean = true,
    afterOption: (@Composable (String) -> Unit)? = null
) {
    val options = CoreOptionSchema.options(platform).filter { it.category == category }
    if (options.isEmpty()) return
    SettingsSection(title = consolePlatformLabel(platform).takeIf { card }.orEmpty(), card = card) {
        options.forEach { option ->
            val value = values[option.key]?.takeIf(option::accepts) ?: option.defaultValue
            val reset = { onReset?.invoke(option.key) ?: onChange(option.key, option.defaultValue) }
            val help = coreOptionHelpText(platform, option)
            when {
                option.values.toSet() == setOf("true", "false") || option.values.toSet() == setOf("ON", "OFF") ->
                    ToggleItem(
                        icon = Icons.Rounded.Tune, title = coreOptionTitle(option), subtitle = coreOptionRestartLabel(option),
                        checked = value == "true" || value == "ON",
                        onCheckedChange = { onChange(option.key, if (option.values.contains("true")) it.toString() else if (it) "ON" else "OFF") },
                        helpText = help, onResetToDefault = reset
                    )
                option.values.size > 20 -> SliderItem(
                    icon = Icons.Rounded.Tune, title = coreOptionTitle(option), subtitle = coreOptionRestartLabel(option),
                    value = option.values.indexOf(value).coerceAtLeast(0).toFloat(),
                    range = 0f..option.values.lastIndex.toFloat(), steps = option.values.size - 2,
                    onValueChange = { onChange(option.key, option.values[it.roundToInt().coerceIn(option.values.indices)]) },
                    valueLabel = { coreOptionNumericValue(option.key, option.values[it.roundToInt().coerceIn(option.values.indices)]) },
                    helpText = help, onResetToDefault = reset
                )
                else -> CoreStringChoiceSection(
                    title = coreOptionTitle(option), options = option.values.map { it to coreOptionValue(it, option.key) },
                    selectedValue = value, onSelect = { onChange(option.key, it) },
                    helpText = help, onResetToDefault = reset, subtitle = coreOptionRestartLabel(option)
                )
            }
            afterOption?.invoke(option.key)
        }
    }
}

@Composable
internal fun coreOptionRestartLabel(option: CoreOptionDefinition): String =
    if (option.restartRequired) stringResource(R.string.core_option_restart_required) else ""

@Composable
internal fun coreOptionHelpText(platform: ConsolePlatform, option: CoreOptionDefinition): String {
    val defaultLabel = if (option.values.size > 20) {
        coreOptionNumericValue(option.key, option.defaultValue)
    } else {
        coreOptionValue(option.defaultValue, option.key)
    }
    return listOf(
        stringResource(requireNotNull(coreOptionHelpResource(platform, option.key))),
        stringResource(R.string.core_option_help_recommended_default, defaultLabel),
        coreOptionRestartLabel(option)
    ).filter(String::isNotBlank).joinToString("\n\n")
}

internal fun coreOptionNumericValue(key: String, value: String): String = when {
    key == "volume" || key == "interference_volume" || key == "gamepad_volume" || key == "cpu_clock" || key.endsWith("overclock") -> "$value%"
    key == "speed" -> "${value}×"
    else -> value
}

@Composable
internal fun coreOptionTitle(option: CoreOptionDefinition): String = stringResource(when (option.key) {
    "n64_resolution" -> R.string.settings_upscale
    "n64_framebuffer" -> R.string.core_option_n64_framebuffer
    "n64_rsp" -> R.string.core_option_n64_rsp
    "widescreen_hack" -> R.string.gcwii_option_widescreen_hack
    "msaa" -> R.string.gcwii_option_msaa
    "anisotropy" -> R.string.gcwii_option_anisotropy
    "texture_filtering" -> R.string.gcwii_option_texture_filtering
    "shader_compilation" -> R.string.gcwii_option_shader_compilation
    "shader_cache" -> R.string.gcwii_option_shader_cache
    "wait_for_shaders" -> R.string.gcwii_option_wait_for_shaders
    "vsync" -> R.string.gcwii_option_vsync
    "backend_multithreading" -> R.string.gcwii_option_backend_multithreading
    "skip_efb_access" -> R.string.gcwii_option_skip_efb_access
    "efb_texture_only" -> R.string.gcwii_option_efb_texture_only
    "xfb_texture_only" -> R.string.gcwii_option_xfb_texture_only
    "defer_efb_copies" -> R.string.gcwii_option_defer_efb_copies
    "immediate_xfb" -> R.string.gcwii_option_immediate_xfb
    "skip_duplicate_xfbs" -> R.string.gcwii_option_skip_duplicate_xfbs
    "scaled_efb_copy" -> R.string.gcwii_option_scaled_efb_copy
    "ignore_format_changes" -> R.string.gcwii_option_ignore_format_changes
    "texture_cache_accuracy" -> R.string.gcwii_option_texture_cache_accuracy
    "gpu_texture_decoding" -> R.string.gcwii_option_gpu_texture_decoding
    "fast_depth" -> R.string.gcwii_option_fast_depth
    "disable_bbox" -> R.string.gcwii_option_disable_bbox
    "vertex_rounding" -> R.string.gcwii_option_vertex_rounding
    "disable_fog" -> R.string.gcwii_option_disable_fog
    "disable_copy_filter" -> R.string.gcwii_option_disable_copy_filter
    "force_true_color" -> R.string.gcwii_option_force_true_color
    "per_pixel_lighting" -> R.string.gcwii_option_per_pixel_lighting
    "hires_textures" -> R.string.gcwii_option_hires_textures
    "cache_hires_textures" -> R.string.gcwii_option_cache_hires_textures
    "save_texture_cache" -> R.string.gcwii_option_save_texture_cache
    "mmu" -> R.string.gcwii_option_mmu
    "accurate_cpu_cache" -> R.string.gcwii_option_accurate_cpu_cache
    "fprf" -> R.string.gcwii_option_fprf
    "accurate_nans" -> R.string.gcwii_option_accurate_nans
    "accurate_fmadds" -> R.string.gcwii_option_accurate_fmadds
    "fastmem" -> R.string.gcwii_option_fastmem
    "fast_disc" -> R.string.gcwii_option_fast_disc
    "cpu_clock" -> R.string.gcwii_option_cpu_clock
    "dsp_jit" -> R.string.gcwii_option_dsp_jit
    "dsp_thread" -> R.string.gcwii_option_dsp_thread
    "audio_backend" -> R.string.gcwii_option_audio_backend
    "audio_buffer_size" -> R.string.gcwii_option_audio_buffer_size
    "audio_preserve_pitch" -> R.string.gcwii_option_audio_preserve_pitch
    "audio_fill_gaps" -> R.string.gcwii_option_audio_fill_gaps
    "gc_language" -> R.string.gcwii_option_gc_language
    "wii_speaker" -> R.string.gcwii_option_wii_speaker
    "graphics_backend" -> R.string.settings_renderer
    "resolution" -> R.string.settings_upscale
    "audio_enabled" -> R.string.settings_audio_tab
    "volume" -> R.string.settings_audio_volume
    "aspect_ratio" -> R.string.settings_aspect_ratio
    "ecd_cpu_overclock" -> R.string.settings_core_label_cpu_clock_percentage
    "cpu_backend" -> R.string.core_option_cpu_backend
    "dual_core" -> R.string.core_option_dual_core
    "dsp_hle" -> R.string.core_option_dsp_hle
    "speed" -> R.string.core_option_speed
    "wii_profile" -> R.string.core_option_wii_profile
    "wii_motion" -> R.string.core_option_wii_motion
    "n64_pak" -> R.string.core_option_n64_pak
    "video_filter" -> R.string.core_option_video_filter
    "color_correction" -> R.string.core_option_color_correction
    "unlimited_sprites", "ecd_ppu_no_sprite_limit" -> R.string.core_option_unlimited_sprites
    "ecd_ppu_fast" -> R.string.core_option_ppu_fast
    "ecd_dsp_fast" -> R.string.core_option_dsp_fast
    "ecd_entropy" -> R.string.core_option_entropy
    "ecd_blur_emulation" -> R.string.core_option_blur
    "ecd_ppu_show_overscan" -> R.string.core_option_overscan
    "ecd_hotfixes" -> R.string.core_option_hotfixes
    "ecd_mode7_scale" -> R.string.core_option_mode7_scale
    "ecd_sa1_overclock" -> R.string.core_option_sa1_clock
    "ecd_sfx_overclock" -> R.string.core_option_sfx_clock
    "ecd_cpu_fastmath" -> R.string.core_option_fast_math
    "ecd_ppu_deinterlace" -> R.string.core_option_deinterlace
    "ecd_ppu_no_vram_blocking" -> R.string.core_option_no_vram_blocking
    "ecd_mode7_perspective" -> R.string.core_option_mode7_perspective
    "ecd_mode7_supersample" -> R.string.core_option_mode7_supersample
    "ecd_mode7_mosaic" -> R.string.core_option_mode7_mosaic
    "ecd_dsp_cubic" -> R.string.core_option_dsp_cubic
    "ecd_dsp_echo_shadow" -> R.string.core_option_dsp_echo_shadow
    "ecd_coprocessor_delayed_sync" -> R.string.core_option_delayed_sync
    "ecd_coprocessor_prefer_hle" -> R.string.core_option_prefer_hle
    "ecd_run_ahead_frames", "run_ahead_frames" -> R.string.core_option_run_ahead
    "ecd_video_filter" -> R.string.core_option_video_signal
    "rewind" -> R.string.settings_rewind
    "frameskip" -> R.string.core_option_frameskip
    "idle_optimization" -> R.string.core_option_idle_optimization
    "allow_opposing_directions" -> R.string.core_option_allow_opposing_directions
    "palette" -> R.string.core_option_palette
    "highpass_filter" -> R.string.core_option_highpass_filter
    "interference_volume" -> R.string.core_option_interference_volume
    "main_screen" -> R.string.core_option_wiiu_main_screen
    "upscale_filter" -> R.string.core_option_wiiu_upscale_filter
    "downscale_filter" -> R.string.core_option_wiiu_downscale_filter
    "upscale_sharpness" -> R.string.core_option_wiiu_upscale_sharpness
    "async_shaders" -> R.string.core_option_wiiu_async_shaders
    "accurate_barriers" -> R.string.core_option_wiiu_accurate_barriers
    "gpu_sync" -> R.string.core_option_wiiu_gpu_sync
    "accurate_shader_math" -> R.string.core_option_wiiu_accurate_shader_math
    "turnip_sysmem" -> R.string.core_option_wiiu_turnip_sysmem
    "thread_quantum" -> R.string.core_option_wiiu_thread_quantum
    "power_saving" -> R.string.core_option_wiiu_power_saving
    "language" -> R.string.core_option_wiiu_language
    "boot_sound" -> R.string.core_option_wiiu_boot_sound
    "gamepad_volume" -> R.string.core_option_wiiu_gamepad_volume
    "audio_latency" -> R.string.core_option_wiiu_audio_latency
    "controller" -> R.string.core_option_wiiu_controller
    "other_controllers" -> R.string.core_option_wiiu_other_controllers
    "motion" -> R.string.core_option_wiiu_motion
    "motion_stick" -> R.string.core_option_wiiu_motion_stick
    "rumble" -> R.string.core_option_wiiu_rumble
    "colour_mode" -> R.string.core_option_vb_colours
    "colour_packs" -> R.string.core_option_vb_colour_packs
    "colour_palette" -> R.string.core_option_vb_palette
    "colour_gradient" -> R.string.core_option_vb_gradient
    "colour_tint" -> R.string.core_option_vb_tint
    "view_mode" -> R.string.core_option_vb_view
    "low_battery" -> R.string.core_option_vb_low_battery
    else -> error("Missing core option title: ${option.key}")
})

@Composable
internal fun coreOptionValue(value: String, key: String): String = when {
    key == "resolution" -> "${value}×"
    key == "n64_resolution" -> n64ResolutionValue(value)
    key == "msaa" && value != "1" -> "${value}× MSAA"
    key == "msaa" -> stringResource(R.string.settings_core_choice_disabled)
    key == "anisotropy" && value != "default" -> "${value}×"
    key == "audio_buffer_size" || key == "audio_latency" -> "$value ms"
    key == "upscale_sharpness" -> "$value%"
    else -> coreOptionChoiceValue(value)
}

/**
 * The N64 core stores render sizes, exact steps of the console's 320x240 output. Present them the
 * same way as every other console's image-quality picker instead of leaking raw sizes into the UI.
 */
internal fun n64ResolutionMultiplier(value: String): Int? =
    (1..CoreCapabilities.MAX_SCALE).firstOrNull { value == "${320 * it}x${240 * it}" }

@Composable
private fun n64ResolutionValue(value: String): String {
    val multiplier = n64ResolutionMultiplier(value) ?: return value
    return if (multiplier == 1) stringResource(R.string.settings_upscale_native) else "${multiplier}×"
}

@Composable
private fun coreOptionChoiceValue(value: String): String = when (value) {
    "true", "ON" -> stringResource(R.string.settings_core_choice_enabled)
    "false", "OFF" -> stringResource(R.string.settings_core_choice_disabled)
    "default" -> stringResource(R.string.gcwii_choice_default)
    "stretch" -> stringResource(R.string.gcwii_choice_stretch)
    "specialized" -> stringResource(R.string.gcwii_choice_specialized)
    "hybrid" -> stringResource(R.string.gcwii_choice_hybrid)
    "exclusive" -> stringResource(R.string.gcwii_choice_exclusive)
    "skip" -> stringResource(R.string.gcwii_choice_skip)
    "safe" -> stringResource(R.string.gcwii_choice_safe)
    "balanced" -> stringResource(R.string.gcwii_choice_balanced)
    "fast" -> stringResource(R.string.gcwii_choice_fast)
    "cached_interpreter" -> stringResource(R.string.gcwii_choice_cached_interpreter)
    "english" -> stringResource(R.string.gcwii_choice_english)
    "german" -> stringResource(R.string.gcwii_choice_german)
    "french" -> stringResource(R.string.gcwii_choice_french)
    "spanish" -> stringResource(R.string.gcwii_choice_spanish)
    "italian" -> stringResource(R.string.gcwii_choice_italian)
    "dutch" -> stringResource(R.string.gcwii_choice_dutch)
    "vulkan" -> stringResource(R.string.settings_renderer_vulkan)
    "auto" -> stringResource(R.string.settings_aspect_ratio_auto)
    "pixel" -> "1:1"
    "opengl" -> stringResource(R.string.settings_renderer_opengl)
    "jit" -> "JIT"
    "hle" -> "HLE"
    "parallel" -> "LLE (JIT)"
    "cxd4" -> "LLE (${stringResource(R.string.core_option_interpreter)})"
    "interpreter" -> stringResource(R.string.core_option_interpreter)
    "nearest" -> stringResource(R.string.core_option_nearest)
    "linear" -> stringResource(R.string.core_option_linear)
    "tv" -> stringResource(R.string.core_option_wiiu_screen_tv)
    "gamepad" -> "GamePad"
    "pro" -> "Pro Controller"
    "bicubic" -> "Bicubic"
    "hermite" -> "Hermite"
    "fsr" -> "FSR"
    "sgsr" -> "SGSR"
    "sgsr_edge" -> stringResource(R.string.core_option_wiiu_sgsr_edge)
    "full" -> stringResource(R.string.core_option_wiiu_full)
    "multicore" -> stringResource(R.string.core_option_wiiu_multicore)
    "singlecore" -> stringResource(R.string.core_option_wiiu_singlecore)
    "japanese" -> stringResource(R.string.core_option_wiiu_japanese)
    "chinese" -> stringResource(R.string.core_option_wiiu_chinese)
    "korean" -> stringResource(R.string.core_option_wiiu_korean)
    "portuguese" -> stringResource(R.string.core_option_wiiu_portuguese)
    "russian" -> stringResource(R.string.core_option_wiiu_russian)
    "taiwanese" -> stringResource(R.string.core_option_wiiu_taiwanese)
    "remote" -> "Wii Remote"
    "sideways" -> stringResource(R.string.core_option_wii_sideways)
    "shake" -> stringResource(R.string.wii_shake)
    "tilt" -> stringResource(R.string.core_option_wii_motion_tilt)
    "memory" -> "Controller Pak"
    "rumble" -> "Rumble Pak"
    "nunchuk" -> "Wii Remote + Nunchuk"
    "classic" -> "Wii Classic Controller"
    "gamecube" -> "GameCube Controller"
    "Low" -> stringResource(R.string.core_option_low)
    "High" -> stringResource(R.string.core_option_high)
    "off" -> stringResource(R.string.settings_core_choice_disabled)
    "accurate" -> stringResource(R.string.core_option_hardware)
    "remove_dc" -> "DC = 0"
    "dmg" -> "Game Boy"
    "pocket" -> "Game Boy Pocket"
    "light" -> "Game Boy Light"
    "grey" -> stringResource(R.string.core_option_greyscale)
    "detect" -> stringResource(R.string.core_option_detect)
    "remove" -> stringResource(R.string.core_option_remove)
    "ignore" -> stringResource(R.string.core_option_ignore)
    "game" -> stringResource(R.string.core_option_vb_colours_game)
    "multicolor" -> stringResource(R.string.core_option_vb_palette)
    "gradient" -> stringResource(R.string.core_option_vb_gradient)
    "tint" -> stringResource(R.string.core_option_vb_tint)
    "left" -> stringResource(R.string.core_option_vb_left_eye)
    "right" -> stringResource(R.string.core_option_vb_right_eye)
    "side_by_side" -> stringResource(R.string.settings_core_choice_layout_side_by_side)
    "side_by_side_tv" -> stringResource(R.string.core_option_vb_side_by_side_tv)
    "cross_eyed" -> stringResource(R.string.core_option_vb_cross_eyed)
    "top_bottom" -> stringResource(R.string.core_option_vb_top_bottom)
    "top_bottom_tv" -> stringResource(R.string.core_option_vb_top_bottom_tv)
    "red_cyan" -> stringResource(R.string.core_option_vb_red_cyan)
    "green_magenta" -> stringResource(R.string.core_option_vb_green_magenta)
    "amber_blue" -> stringResource(R.string.core_option_vb_amber_blue)
    "arcade" -> stringResource(R.string.core_option_vb_arcade)
    "neon" -> stringResource(R.string.core_option_vb_neon)
    "candy" -> stringResource(R.string.core_option_vb_candy)
    "fire_leaf" -> stringResource(R.string.core_option_vb_fire_leaf)
    "tropical" -> stringResource(R.string.core_option_vb_tropical)
    "retro_pc" -> stringResource(R.string.core_option_vb_retro_pc)
    "jade" -> stringResource(R.string.core_option_vb_jade)
    "ocean" -> stringResource(R.string.core_option_vb_ocean)
    "sunset" -> stringResource(R.string.core_option_vb_sunset)
    "ember" -> stringResource(R.string.core_option_vb_ember)
    "frost" -> stringResource(R.string.core_option_vb_frost)
    "toxic" -> stringResource(R.string.core_option_vb_toxic)
    "lcd_light" -> stringResource(R.string.core_option_vb_lcd_light)
    "lcd_dark" -> stringResource(R.string.core_option_vb_lcd_dark)
    "super_warm" -> stringResource(R.string.core_option_vb_warm)
    "paper" -> stringResource(R.string.core_option_vb_paper)
    "red" -> stringResource(R.string.core_option_vb_red)
    "orange" -> stringResource(R.string.core_option_vb_orange)
    "yellow" -> stringResource(R.string.core_option_vb_yellow)
    "lime" -> stringResource(R.string.core_option_vb_lime)
    "green" -> stringResource(R.string.core_option_vb_green)
    "mint" -> stringResource(R.string.core_option_vb_mint)
    "sky" -> stringResource(R.string.core_option_vb_sky)
    "cyan" -> stringResource(R.string.core_option_vb_cyan)
    "lavender" -> stringResource(R.string.core_option_vb_lavender)
    "white" -> stringResource(R.string.core_option_vb_white)
    "coral" -> stringResource(R.string.core_option_vb_coral)
    "None", "OFF" -> stringResource(R.string.settings_core_choice_disabled)
    else -> value
}
