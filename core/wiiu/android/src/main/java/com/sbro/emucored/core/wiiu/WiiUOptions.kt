// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

enum class WiiUOptionGroup { GRAPHICS, EMULATION, AUDIO, CONTROLS }

/** [values] is empty for free text. [restart]: takes effect with the next start of the game. */
data class WiiUOption(
    val key: String,
    val group: WiiUOptionGroup,
    val default: String,
    val values: List<String>,
    val restart: Boolean = false
) {
    fun accepts(value: String): Boolean = values.isEmpty() || value in values
}

/** What the core takes. The bridge holds the same table (WiiUOptions.cpp); a test keeps them equal. */
object WiiUOptions {
    /** Free text for the launch code, not for a settings screen. */
    const val GRAPHICS_PACKS = "graphics_packs"
    const val CUSTOM_DRIVER_PATH = "custom_driver_path"
    /** Folders of cheats, one per line, each a pack that only changes the game's code. Switched while the game runs. */
    const val CHEATS = "cheats"

    private fun choice(key: String, group: WiiUOptionGroup, default: String, vararg values: String, restart: Boolean = false) =
        WiiUOption(key, group, default, values.toList(), restart)
    private fun toggle(key: String, group: WiiUOptionGroup, default: Boolean = true, restart: Boolean = false) =
        choice(key, group, default.toString(), "true", "false", restart = restart)
    private fun number(key: String, group: WiiUOptionGroup, default: Int, step: Int) =
        WiiUOption(key, group, default.toString(), (0..100 step step).map(Int::toString))

    val all: List<WiiUOption> = listOf(
        choice("resolution", WiiUOptionGroup.GRAPHICS, "1", "0.5", "0.75", "1", "1.5", "2", "3", "4", "5", "6", "7", "8", "9", "10", restart = true),
        WiiUOption(GRAPHICS_PACKS, WiiUOptionGroup.GRAPHICS, "", emptyList(), restart = true),
        WiiUOption(CHEATS, WiiUOptionGroup.EMULATION, "", emptyList()),
        choice("aspect_ratio", WiiUOptionGroup.GRAPHICS, "auto", "auto", "stretch"),
        choice("main_screen", WiiUOptionGroup.GRAPHICS, "tv", "tv", "gamepad"),
        choice("upscale_filter", WiiUOptionGroup.GRAPHICS, "linear", "linear", "bicubic", "hermite", "nearest", "fsr", "sgsr", "sgsr_edge"),
        choice("downscale_filter", WiiUOptionGroup.GRAPHICS, "linear", "linear", "bicubic", "hermite", "nearest"),
        number("upscale_sharpness", WiiUOptionGroup.GRAPHICS, 100, 10),
        toggle("vsync", WiiUOptionGroup.GRAPHICS, false),
        toggle("async_shaders", WiiUOptionGroup.GRAPHICS),
        toggle("accurate_barriers", WiiUOptionGroup.GRAPHICS),
        choice("gpu_sync", WiiUOptionGroup.GRAPHICS, "auto", "auto", "full", "fast", restart = true),
        choice("accurate_shader_math", WiiUOptionGroup.GRAPHICS, "auto", "auto", "true", "false", restart = true),
        toggle("turnip_sysmem", WiiUOptionGroup.GRAPHICS, restart = true),
        WiiUOption(CUSTOM_DRIVER_PATH, WiiUOptionGroup.GRAPHICS, "", emptyList(), restart = true),
        choice("cpu_backend", WiiUOptionGroup.EMULATION, "auto", "auto", "multicore", "singlecore", "interpreter", restart = true),
        choice("thread_quantum", WiiUOptionGroup.EMULATION, "auto", "auto", "20000", "45000", "60000", "80000", "100000", restart = true),
        toggle("power_saving", WiiUOptionGroup.EMULATION, false),
        choice("language", WiiUOptionGroup.EMULATION, "english", "japanese", "english", "french", "german", "italian", "spanish",
            "chinese", "korean", "dutch", "portuguese", "russian", "taiwanese", restart = true),
        toggle("boot_sound", WiiUOptionGroup.EMULATION, false, restart = true),
        toggle("audio_enabled", WiiUOptionGroup.AUDIO),
        number("volume", WiiUOptionGroup.AUDIO, 100, 1),
        number("gamepad_volume", WiiUOptionGroup.AUDIO, 50, 1),
        choice("audio_latency", WiiUOptionGroup.AUDIO, "24", "12", "24", "36", "48", "72", "96"),
        choice("controller", WiiUOptionGroup.CONTROLS, "gamepad", "gamepad", "pro", "remote", "sideways", "nunchuk"),
        choice("other_controllers", WiiUOptionGroup.CONTROLS, "pro", "pro", "remote", "sideways", "nunchuk"),
        toggle("motion", WiiUOptionGroup.CONTROLS),
        toggle("motion_stick", WiiUOptionGroup.CONTROLS, false),
        toggle("rumble", WiiUOptionGroup.CONTROLS),
    )
    private val byKey = all.associateBy(WiiUOption::key)
    operator fun get(key: String): WiiUOption? = byKey[key]

    /** Defaults, overlaid with every value this core knows and accepts; the rest is left out. */
    fun resolve(values: Map<String, String>): Map<String, String> =
        all.associate { it.key to (values[it.key]?.takeIf(it::accepts) ?: it.default) }
}

/** One community graphic pack to turn on: its folder below "graphicPacks" and the presets chosen in it. */
data class WiiUGraphicPack(val path: String, val presets: Map<String, String> = emptyMap()) {
    companion object {
        /** The value of [WiiUOptions.GRAPHICS_PACKS]. */
        fun encode(packs: List<WiiUGraphicPack>): String = packs.joinToString("\n") { pack ->
            (listOf(pack.path) + pack.presets.map { (category, preset) -> "$category=$preset" }).joinToString("\t")
        }
    }
}
