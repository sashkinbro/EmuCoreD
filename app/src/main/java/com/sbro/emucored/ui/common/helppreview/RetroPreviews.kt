// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import com.sbro.emucored.R

private val OFF_ON = R.string.help_preview_off to R.string.help_preview_on
private val LESS_MORE = R.string.help_preview_less to R.string.help_preview_more

private fun split(drawer: PreviewDrawer, labels: Pair<Int, Int>? = OFF_ON, text: PreviewLabelText? = null) =
    CustomPreview(drawer, layout = PreviewLayout.Split, labels = labels, labelText = text)

private fun sides(drawer: PreviewDrawer, labels: Pair<Int, Int>? = OFF_ON, text: PreviewLabelText? = null) =
    CustomPreview(drawer, layout = PreviewLayout.SideBySide, labels = labels, labelText = text)

/** A label pair built from a string resource on the left and a fixed token on the right (or the reverse). */
private fun resAndText(res: Int, token: String) = PreviewLabelText { it.getString(res) to token }

/**
 * Help previews for the retro cores: NES, SNES, Game Boy / Color, GBA and N64
 * (ECD) core options. Labels name the real choices the option rows show.
 */
internal val retroPreviews: List<Pair<Int, CustomPreview>> = listOf(
    // Picture: shared by the 2D consoles (and N64 for aspect ratio, every console for sound).
    R.string.core_option_help_video_filter to split(retroVideoFilter, R.string.core_option_nearest to R.string.core_option_linear),
    R.string.core_option_help_aspect_ratio_frame to sides(retroAspect, null, resAndText(R.string.settings_aspect_ratio_auto, "16:9")),
    R.string.core_option_help_audio_enabled to CustomPreview(retroAudioEnabled, usesScene = true, labels = OFF_ON),

    // Game Boy, Game Boy Color, GBA.
    R.string.core_option_help_palette to split(retroPalette, null, previewTexts("Game Boy", "Game Boy Light")),
    R.string.core_option_help_color_correction to split(retroColorCorrection),
    R.string.core_option_help_highpass_filter to sides(retroHighpass, R.string.settings_core_choice_disabled to R.string.core_option_hardware),
    R.string.core_option_help_interference_volume to sides(retroInterference, LESS_MORE),
    R.string.core_option_help_frameskip to split(retroFrameskip, null, previewTexts("0", "3")),
    R.string.core_option_help_idle_optimization to sides(retroIdleLoop, R.string.core_option_ignore to R.string.core_option_detect),
    R.string.core_option_help_allow_opposing_directions to sides(retroOpposing),

    // NES.
    R.string.core_option_help_unlimited_sprites to split(retroSpriteLimit(nes = true)),

    // SNES picture.
    R.string.core_option_help_ecd_ppu_fast to sides(retroPpuFast),
    R.string.core_option_help_ecd_blur_emulation to split(retroBlur),
    R.string.core_option_help_ecd_ppu_no_sprite_limit to split(retroSpriteLimit(nes = false)),
    R.string.core_option_help_ecd_ppu_show_overscan to sides(retroOverscan),
    R.string.core_option_help_ecd_ppu_deinterlace to split(retroDeinterlace),
    R.string.core_option_help_ecd_ppu_no_vram_blocking to sides(retroVramBlocking),
    R.string.core_option_help_ecd_video_filter to split(retroVideoSignal, null, resAndText(R.string.settings_core_choice_disabled, "NTSC")),
    R.string.core_option_help_ecd_mode7_scale to split(retroMode7Scale, null, previewTexts("1x", "4x")),
    R.string.core_option_help_ecd_mode7_perspective to split(retroMode7Perspective),
    R.string.core_option_help_ecd_mode7_supersample to split(retroMode7Supersample),
    R.string.core_option_help_ecd_mode7_mosaic to split(retroMode7Mosaic),

    // SNES processors and cartridge chips.
    R.string.core_option_help_ecd_cpu_overclock to sides(retroOverclock(RetroClock.CPU), LESS_MORE),
    R.string.core_option_help_ecd_sa1_overclock to sides(retroOverclock(RetroClock.SA1), LESS_MORE),
    R.string.core_option_help_ecd_sfx_overclock to sides(retroOverclock(RetroClock.SUPER_FX), LESS_MORE),
    R.string.core_option_help_ecd_cpu_fastmath to sides(retroFastMath),
    R.string.core_option_help_ecd_coprocessor_delayed_sync to sides(retroDelayedSync),
    R.string.core_option_help_ecd_coprocessor_prefer_hle to sides(retroPreferHle),
    R.string.core_option_help_ecd_run_ahead_frames to sides(retroRunAhead, null, resAndText(R.string.settings_core_choice_disabled, "1")),
    R.string.core_option_help_ecd_entropy to sides(retroEntropy, R.string.core_option_low to R.string.core_option_high),
    R.string.core_option_help_ecd_hotfixes to sides(retroHotfixes),

    // SNES audio.
    R.string.core_option_help_ecd_dsp_fast to sides(retroDspFast),
    R.string.core_option_help_ecd_dsp_cubic to sides(retroDspCubic),
    R.string.core_option_help_ecd_dsp_echo_shadow to sides(retroEchoShadow),

    // N64.
    R.string.core_option_help_n64_resolution to split(retroN64Resolution, null, resAndText(R.string.settings_upscale_native, "4×")),
    R.string.core_option_help_n64_framebuffer to sides(retroN64Framebuffer),
    R.string.core_option_help_n64_rsp to sides(retroN64Rsp, null, previewTexts("HLE", "LLE (JIT)"))
)
