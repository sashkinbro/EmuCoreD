// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.platform

/** Explicit presentation metadata; intentionally independent of Android resources.
 * Text follows the native adapter bindings, not similarly named frontend options.
 * DS and 3DS retain their existing legacy help registries.
 */
object CoreOptionHelp {
    fun entries(platform: ConsolePlatform): Map<String, String> = CoreOptionSchema.options(platform)
        .mapNotNull { option -> resourceName(platform, option.key)?.let { option.key to it } }.toMap()

    private fun keys(value: String) = value.trim().split(Regex("\\s+")).toSet()
    private val frame = keys("video_filter audio_enabled aspect_ratio rewind")
    private const val runAhead = "run_ahead_frames"
    private val handheld = keys("highpass_filter interference_volume")
    private val gba = keys("frameskip volume idle_optimization allow_opposing_directions")
    private val gcWii = keys("""
        graphics_backend resolution aspect_ratio widescreen_hack msaa anisotropy texture_filtering
        shader_compilation shader_cache wait_for_shaders vsync backend_multithreading skip_efb_access
        efb_texture_only xfb_texture_only defer_efb_copies immediate_xfb skip_duplicate_xfbs scaled_efb_copy
        ignore_format_changes texture_cache_accuracy gpu_texture_decoding fast_depth disable_bbox
        vertex_rounding disable_fog disable_copy_filter force_true_color per_pixel_lighting hires_textures
        cache_hires_textures save_texture_cache cpu_backend dual_core mmu accurate_cpu_cache fprf
        accurate_nans accurate_fmadds fastmem fast_disc cpu_clock dsp_hle dsp_jit dsp_thread
        audio_backend audio_enabled volume audio_buffer_size audio_preserve_pitch audio_fill_gaps speed
    """)
    /** Options whose name another console uses too, but which work differently here. */
    private val wiiUOwn = keys("resolution aspect_ratio vsync cpu_backend volume rumble language motion controller")
    private val wiiU = wiiUOwn + keys("""
        main_screen upscale_filter upscale_sharpness downscale_filter async_shaders accurate_barriers gpu_sync
        accurate_shader_math turnip_sysmem thread_quantum power_saving boot_sound audio_enabled gamepad_volume
        audio_latency other_controllers motion_stick
    """)
    private val snes = keys("""
        ecd_ppu_fast ecd_dsp_fast ecd_entropy ecd_blur_emulation ecd_ppu_no_sprite_limit
        ecd_ppu_show_overscan ecd_hotfixes ecd_mode7_scale ecd_cpu_overclock ecd_sa1_overclock
        ecd_sfx_overclock ecd_cpu_fastmath ecd_ppu_deinterlace ecd_ppu_no_vram_blocking
        ecd_mode7_perspective ecd_mode7_supersample ecd_mode7_mosaic ecd_dsp_cubic
        ecd_dsp_echo_shadow ecd_coprocessor_delayed_sync ecd_coprocessor_prefer_hle
        ecd_run_ahead_frames ecd_video_filter
    """)

    private val virtualBoy = keys("""
        colour_mode colour_packs colour_palette colour_gradient colour_tint view_mode low_battery
    """)

    fun resourceName(platform: ConsolePlatform, key: String): String? {
        val available = when (platform) {
            ConsolePlatform.NDS, ConsolePlatform.N3DS -> emptySet()
            ConsolePlatform.N64 -> setOf("n64_resolution", "n64_framebuffer", "n64_rsp", "n64_pak", "aspect_ratio", "audio_enabled", "cpu_backend")
            ConsolePlatform.GAMECUBE -> gcWii + "gc_language"
            ConsolePlatform.WII -> gcWii + setOf("wii_profile", "wii_motion", "wii_speaker")
            ConsolePlatform.WIIU -> wiiU
            ConsolePlatform.GBA -> frame + runAhead + gba
            ConsolePlatform.GB -> frame + runAhead + handheld + "palette"
            ConsolePlatform.GBC -> frame + runAhead + handheld + "color_correction"
            ConsolePlatform.NES -> frame + runAhead + "unlimited_sprites"
            ConsolePlatform.SNES -> frame + snes
            ConsolePlatform.VB -> frame + runAhead + virtualBoy
        }
        if (key !in available) return null
        val variant = if (platform == ConsolePlatform.WIIU && key != "audio_enabled") "wiiu_$key" else if (key in virtualBoy) "vb_$key" else if (key == "aspect_ratio") {
            if (platform == ConsolePlatform.GAMECUBE || platform == ConsolePlatform.WII) "aspect_ratio_gcwii"
            else "aspect_ratio_frame"
        } else if (key == runAhead) "ecd_run_ahead_frames" else key
        return "core_option_help_$variant"
    }
}
