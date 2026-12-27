// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.platform

/** The values passed to JNI, kept separate from translated presentation labels. */
data class CoreOptionDefinition(
    val key: String,
    val category: SettingsCategory,
    val defaultValue: String,
    val values: List<String>,
    val restartRequired: Boolean = false
) {
    fun accepts(value: String): Boolean = value in values
}

/** Only options implemented by EmuCoreD's adapters belong here. the 3DS and DS cores have stores of their own. */
object CoreOptionSchema {
    /** The SNES options had another prefix before the ECD names. */
    fun currentKey(stored: String): String =
        if (stored.startsWith(OLD_SNES_PREFIX)) "ecd_" + stored.removePrefix(OLD_SNES_PREFIX) else stored

    private const val OLD_SNES_PREFIX = "bsnes_"

    private fun option(key: String, category: SettingsCategory, default: String, vararg values: String,
                       restart: Boolean = false) = CoreOptionDefinition(key, category, default, values.toList(), restart)
    private fun toggle(key: String, category: SettingsCategory, default: Boolean = true, restart: Boolean = false) =
        option(key, category, default.toString(), "true", "false", restart = restart)
    private val audio = toggle("audio_enabled", SettingsCategory.Audio)
    private val filter = option("video_filter", SettingsCategory.Graphics, "nearest", "nearest", "linear")
    private val frame = listOf(filter, audio,
        option("aspect_ratio", SettingsCategory.Graphics, "auto", "auto", "pixel", "4:3", "16:9"),
        toggle("rewind", SettingsCategory.Emulation, false))
    private val runAhead = option("run_ahead_frames", SettingsCategory.Emulation, "OFF", "OFF", "1", "2", "3", "4")
    private val handheldAudio = listOf(
        option("highpass_filter", SettingsCategory.Audio, "accurate", "off", "accurate", "remove_dc"),
        CoreOptionDefinition("interference_volume", SettingsCategory.Audio, "0", (0..100).map(Int::toString))
    )
    /** The console has shades of one colour: the names of the colours and pictures as the core knows them. */
    private val virtualBoy = listOf(
        option("colour_mode", SettingsCategory.Graphics, "game", "game", "auto", "multicolor", "gradient", "tint"),
        toggle("colour_packs", SettingsCategory.Graphics),
        option("colour_palette", SettingsCategory.Graphics, "arcade", "arcade", "neon", "candy", "fire_leaf", "tropical", "retro_pc",
            "jade", "ocean", "sunset", "ember", "frost", "toxic", "lcd_light", "lcd_dark", "super_warm", "paper"),
        option("colour_gradient", SettingsCategory.Graphics, "jade", "jade", "ocean", "sunset", "ember", "frost", "toxic"),
        option("colour_tint", SettingsCategory.Graphics, "red", "red", "orange", "yellow", "lime", "green", "mint", "sky", "cyan",
            "lavender", "white", "coral"),
        option("view_mode", SettingsCategory.Graphics, "left", "left", "right", "side_by_side", "side_by_side_tv", "cross_eyed",
            "top_bottom", "top_bottom_tv", "red_cyan", "green_magenta", "amber_blue"),
        toggle("low_battery", SettingsCategory.Emulation, default = false)
    )
    // Matches the pinned ECD Config bindings. Boot-only entries are restarted by the host.
    private val gcWii = listOf(
        option("graphics_backend", SettingsCategory.Graphics, "vulkan", "vulkan", "opengl", restart = true),
        CoreOptionDefinition("resolution", SettingsCategory.Graphics, "1", (1..CoreCapabilities.MAX_SCALE).map(Int::toString)),
        option("aspect_ratio", SettingsCategory.Graphics, "auto", "auto", "4:3", "16:9", "stretch", "pixel"),
        toggle("widescreen_hack", SettingsCategory.Graphics, false),
        option("msaa", SettingsCategory.Graphics, "1", "1", "2", "4", "8"),
        option("anisotropy", SettingsCategory.Graphics, "default", "default", "1", "2", "4", "8", "16"),
        option("texture_filtering", SettingsCategory.Graphics, "default", "default", "nearest", "linear"),
        option("shader_compilation", SettingsCategory.Graphics, "hybrid", "specialized", "hybrid", "exclusive", "skip", restart = true),
        toggle("shader_cache", SettingsCategory.Graphics, restart = true),
        toggle("wait_for_shaders", SettingsCategory.Graphics, false, restart = true),
        toggle("vsync", SettingsCategory.Graphics, false),
        toggle("backend_multithreading", SettingsCategory.Graphics, restart = true),
        toggle("skip_efb_access", SettingsCategory.Graphics),
        toggle("efb_texture_only", SettingsCategory.Graphics),
        toggle("xfb_texture_only", SettingsCategory.Graphics),
        toggle("defer_efb_copies", SettingsCategory.Graphics),
        toggle("immediate_xfb", SettingsCategory.Graphics, false),
        toggle("skip_duplicate_xfbs", SettingsCategory.Graphics),
        toggle("scaled_efb_copy", SettingsCategory.Graphics),
        toggle("ignore_format_changes", SettingsCategory.Graphics),
        option("texture_cache_accuracy", SettingsCategory.Graphics, "balanced", "safe", "balanced", "fast"),
        toggle("gpu_texture_decoding", SettingsCategory.Graphics, false),
        toggle("fast_depth", SettingsCategory.Graphics),
        toggle("disable_bbox", SettingsCategory.Graphics),
        toggle("vertex_rounding", SettingsCategory.Graphics, false),
        toggle("disable_fog", SettingsCategory.Graphics, false),
        toggle("disable_copy_filter", SettingsCategory.Graphics),
        toggle("force_true_color", SettingsCategory.Graphics),
        toggle("per_pixel_lighting", SettingsCategory.Graphics, false),
        toggle("hires_textures", SettingsCategory.Graphics, false),
        toggle("cache_hires_textures", SettingsCategory.Graphics, false),
        toggle("save_texture_cache", SettingsCategory.Graphics),
        option("cpu_backend", SettingsCategory.Emulation, "jit", "jit", "cached_interpreter", "interpreter", restart = true),
        toggle("dual_core", SettingsCategory.Emulation, restart = true),
        toggle("mmu", SettingsCategory.Emulation, false, restart = true),
        toggle("accurate_cpu_cache", SettingsCategory.Emulation, false, restart = true),
        toggle("fprf", SettingsCategory.Emulation, false, restart = true),
        toggle("accurate_nans", SettingsCategory.Emulation, false, restart = true),
        toggle("accurate_fmadds", SettingsCategory.Emulation, false, restart = true),
        toggle("fastmem", SettingsCategory.Emulation, restart = true),
        toggle("fast_disc", SettingsCategory.Emulation, false, restart = true),
        CoreOptionDefinition("cpu_clock", SettingsCategory.Emulation, "100", (10..400 step 10).map(Int::toString), restartRequired = true),
        toggle("dsp_hle", SettingsCategory.Audio, restart = true),
        toggle("dsp_jit", SettingsCategory.Audio, restart = true),
        toggle("dsp_thread", SettingsCategory.Audio, false, restart = true),
        option("audio_backend", SettingsCategory.Audio, "aaudio", "aaudio", "opensles", restart = true),
        audio,
        CoreOptionDefinition("volume", SettingsCategory.Audio, "100", (0..100).map(Int::toString)),
        CoreOptionDefinition("audio_buffer_size", SettingsCategory.Audio, "80", (20..200 step 10).map(Int::toString)),
        toggle("audio_preserve_pitch", SettingsCategory.Audio, false),
        toggle("audio_fill_gaps", SettingsCategory.Audio),
        CoreOptionDefinition("speed", SettingsCategory.Emulation, "1.0", (1..40).map { "${it / 10}.${it % 10}" })
    )
    fun options(platform: ConsolePlatform): List<CoreOptionDefinition> = when (platform) {
        ConsolePlatform.N3DS, ConsolePlatform.NDS -> emptyList()
        ConsolePlatform.N64 -> listOf(
            // Steps of the 320x240 picture of the console.
            CoreOptionDefinition("n64_resolution", SettingsCategory.Graphics, "640x480",
                (1..CoreCapabilities.MAX_SCALE).map { "${320 * it}x${240 * it}" }, restartRequired = true),
            option("aspect_ratio", SettingsCategory.Graphics, "auto", "auto", "4:3", "16:9"),
            toggle("n64_framebuffer", SettingsCategory.Graphics, restart = true),
            option("cpu_backend", SettingsCategory.Emulation, "jit", "jit", "cached_interpreter", "interpreter", restart = true),
            option("n64_rsp", SettingsCategory.Emulation, "hle", "hle", "parallel", "cxd4", restart = true),
            option("n64_pak", SettingsCategory.Controls, "memory", "memory", "rumble", restart = true),
            audio
        )
        ConsolePlatform.GAMECUBE -> gcWii + option("gc_language", SettingsCategory.Emulation, "english", "english", "german", "french", "spanish", "italian", "dutch", restart = true)
        ConsolePlatform.WII -> gcWii + listOf(
            option("wii_profile", SettingsCategory.Controls, "nunchuk", "remote", "sideways", "nunchuk", "classic", "gamecube", restart = true),
            option("wii_motion", SettingsCategory.Controls, "shake", "off", "shake", "tilt"),
            toggle("wii_speaker", SettingsCategory.Audio, restart = true)
        )
        // The same table as in WiiUOptions.kt of the core module; a test compares both.
        ConsolePlatform.WIIU -> listOf(
            option("resolution", SettingsCategory.Graphics, "1", "0.5", "0.75", "1", "1.5", "2", "3", "4", "5", "6", "7", "8", "9", "10", restart = true),
            option("aspect_ratio", SettingsCategory.Graphics, "auto", "auto", "stretch"),
            option("main_screen", SettingsCategory.Graphics, "tv", "tv", "gamepad"),
            option("upscale_filter", SettingsCategory.Graphics, "linear", "linear", "bicubic", "hermite", "nearest", "fsr", "sgsr", "sgsr_edge"),
            CoreOptionDefinition("upscale_sharpness", SettingsCategory.Graphics, "100", (0..100 step 10).map(Int::toString)),
            option("downscale_filter", SettingsCategory.Graphics, "linear", "linear", "bicubic", "hermite", "nearest"),
            toggle("vsync", SettingsCategory.Graphics, false),
            toggle("async_shaders", SettingsCategory.Graphics),
            toggle("accurate_barriers", SettingsCategory.Graphics),
            option("gpu_sync", SettingsCategory.Graphics, "auto", "auto", "full", "fast", restart = true),
            option("accurate_shader_math", SettingsCategory.Graphics, "auto", "auto", "true", "false", restart = true),
            toggle("turnip_sysmem", SettingsCategory.Graphics, restart = true),
            option("cpu_backend", SettingsCategory.Emulation, "auto", "auto", "multicore", "singlecore", "interpreter", restart = true),
            option("thread_quantum", SettingsCategory.Emulation, "auto", "auto", "20000", "45000", "60000", "80000", "100000", restart = true),
            toggle("power_saving", SettingsCategory.Emulation, false),
            option("language", SettingsCategory.Emulation, "english", "english", "japanese", "french", "german", "italian", "spanish",
                "chinese", "korean", "dutch", "portuguese", "russian", "taiwanese", restart = true),
            toggle("boot_sound", SettingsCategory.Audio, false, restart = true),
            audio,
            CoreOptionDefinition("volume", SettingsCategory.Audio, "100", (0..100).map(Int::toString)),
            CoreOptionDefinition("gamepad_volume", SettingsCategory.Audio, "50", (0..100).map(Int::toString)),
            option("audio_latency", SettingsCategory.Audio, "24", "12", "24", "36", "48", "72", "96"),
            option("controller", SettingsCategory.Controls, "gamepad", "gamepad", "pro", "remote", "sideways", "nunchuk"),
            option("other_controllers", SettingsCategory.Controls, "pro", "pro", "remote", "sideways", "nunchuk"),
            toggle("motion", SettingsCategory.Controls),
            toggle("motion_stick", SettingsCategory.Controls, false),
            toggle("rumble", SettingsCategory.Controls)
        )
        ConsolePlatform.GBA -> frame + runAhead + listOf(
            CoreOptionDefinition("frameskip", SettingsCategory.Emulation, "0", (0..10).map(Int::toString)),
            CoreOptionDefinition("volume", SettingsCategory.Audio, "100", (0..100).map(Int::toString)),
            option("idle_optimization", SettingsCategory.Emulation, "detect", "detect", "remove", "ignore"),
            toggle("allow_opposing_directions", SettingsCategory.Controls, default = false)
        )
        ConsolePlatform.GB -> frame + runAhead + handheldAudio + option("palette", SettingsCategory.Graphics, "dmg", "dmg", "grey", "pocket", "light")
        ConsolePlatform.GBC -> frame + runAhead + handheldAudio + toggle("color_correction", SettingsCategory.Graphics)
        ConsolePlatform.NES -> frame + runAhead + toggle("unlimited_sprites", SettingsCategory.Graphics, default = false)
        ConsolePlatform.VB -> virtualBoy + frame + runAhead
        ConsolePlatform.SNES -> frame + listOf(
            option("ecd_ppu_fast", SettingsCategory.Emulation, "ON", "ON", "OFF", restart = true),
            option("ecd_dsp_fast", SettingsCategory.Audio, "ON", "ON", "OFF", restart = true),
            option("ecd_entropy", SettingsCategory.Emulation, "Low", "Low", "High", "None", restart = true),
            option("ecd_blur_emulation", SettingsCategory.Graphics, "OFF", "ON", "OFF"),
            option("ecd_ppu_no_sprite_limit", SettingsCategory.Graphics, "OFF", "ON", "OFF"),
            option("ecd_ppu_show_overscan", SettingsCategory.Graphics, "OFF", "ON", "OFF"),
            option("ecd_hotfixes", SettingsCategory.Emulation, "OFF", "ON", "OFF", restart = true),
            CoreOptionDefinition("ecd_mode7_scale", SettingsCategory.Graphics, "1x", (1..CoreCapabilities.MAX_SCALE).map { "${it}x" }),
            CoreOptionDefinition("ecd_cpu_overclock", SettingsCategory.Emulation, "100", (10..400 step 10).map(Int::toString)),
            CoreOptionDefinition("ecd_sa1_overclock", SettingsCategory.Emulation, "100", (10..400 step 10).map(Int::toString)),
            CoreOptionDefinition("ecd_sfx_overclock", SettingsCategory.Emulation, "100", (10..800 step 10).map(Int::toString)),
            option("ecd_cpu_fastmath", SettingsCategory.Emulation, "OFF", "ON", "OFF"),
            option("ecd_ppu_deinterlace", SettingsCategory.Graphics, "ON", "ON", "OFF"),
            option("ecd_ppu_no_vram_blocking", SettingsCategory.Graphics, "OFF", "ON", "OFF"),
            option("ecd_mode7_perspective", SettingsCategory.Graphics, "ON", "ON", "OFF"),
            option("ecd_mode7_supersample", SettingsCategory.Graphics, "OFF", "ON", "OFF"),
            option("ecd_mode7_mosaic", SettingsCategory.Graphics, "ON", "ON", "OFF"),
            option("ecd_dsp_cubic", SettingsCategory.Audio, "OFF", "ON", "OFF"),
            option("ecd_dsp_echo_shadow", SettingsCategory.Audio, "OFF", "ON", "OFF"),
            option("ecd_coprocessor_delayed_sync", SettingsCategory.Emulation, "ON", "ON", "OFF"),
            option("ecd_coprocessor_prefer_hle", SettingsCategory.Emulation, "ON", "ON", "OFF", restart = true),
            option("ecd_run_ahead_frames", SettingsCategory.Emulation, "OFF", "OFF", "1", "2", "3", "4"),
            option("ecd_video_filter", SettingsCategory.Graphics, "None", "None", "NTSC (RF)", "NTSC (Composite)", "NTSC (S-Video)", "NTSC (RGB)")
        )
    }

    fun normalize(platform: ConsolePlatform, values: Map<String, String>): Map<String, String> =
        options(platform).mapNotNull { option ->
            values[option.key]?.let { value ->
                // GameCube and Wii offered 11x and 12x once: such a choice becomes the highest one, not the default.
                if (option.key == "resolution" && value.toIntOrNull()?.let { it in 11..12 } == true) option.values.last() else value
            }?.takeIf(option::accepts)?.let { option.key to it }
        }.toMap()

    /** Invalid overrides never discard a valid global setting. Unrecognized keys cannot cross core boundaries. */
    fun resolve(platform: ConsolePlatform, global: Map<String, String> = emptyMap(),
                game: Map<String, String> = emptyMap()): Map<String, String> =
        options(platform).associate { it.key to it.defaultValue } + normalize(platform, global) + normalize(platform, game)
}
