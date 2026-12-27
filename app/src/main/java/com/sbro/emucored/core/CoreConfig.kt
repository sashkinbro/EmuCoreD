// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: LicenseRef-EmuCoreD-Proprietary
package com.sbro.emucored.core

import android.util.Log
import com.sbro.emucored.data.DisplayCrop
import com.sbro.emucored.data.replaceAtomically
import java.io.File

internal fun resolveScreenSwapConfig(launchChoice: Boolean?, sessionChoice: String?, storedChoice: String?): Boolean =
    sessionChoice?.toBooleanStrictOrNull() ?: launchChoice ?: storedChoice?.toBooleanStrictOrNull() ?: false

/**
 * Writes EmuCoreD's settings into the core's own `config.ini`.
 *
 * The core reads its configuration from the user directory, so the app mirrors
 * the values it owns into that file and asks the core to reload them. Keys use
 * the core's ini section names; unknown keys are skipped.
 */
internal object CoreConfig {
    private const val TAG = "CoreConfig"
    private const val CONFIG_DIR = "config"
    private const val CONFIG_FILE_NAME = "config.ini"

    data class Values(
        val renderer: Int,
        val resolutionFactor: Float,
        val aspectRatio: Int,
        val displayCrop: DisplayCrop,
        val audioVolume: Int,
        val audioFastForwardVolume: Int,
        val audioMuted: Boolean,
        val audioOutputLatencyMs: Int,
        val audioMinimalOutputLatency: Boolean,
        val frameSkip: Int,
        val frameLimitEnabled: Boolean,
        val vSyncEnabled: Boolean,
        val fastForwardSpeed: Float,
        val shaderChainEnabled: Boolean = false,
        val shaderChainPreset: String = "",
        val customTextures: Boolean,
        val cheatsEnabled: Boolean,
        val performanceOverlay: Boolean,
        val mediatekAngleOpenGl: Boolean,
        /** -1 keeps the user's stored layout; any other value forces it. */
        val layoutOption: Int = -1,
        /** null keeps the user's stored swap preference. */
        val swapScreens: Boolean? = null,
        /** Compatibility timing defaults for the selected title. */
        val simulate3dsGpuTimings: Boolean = false,
        val delayGameRenderThreadUs: Int = 0
    )

    /** Latest applied app values, so runtime option changes can rewrite the file. */
    @Volatile
    private var lastApplied: Values? = null
    fun currentValues(): Values? = lastApplied

    /** Per-session overrides (per-game core options); never persisted globally. */
    private val transientOverrides = linkedMapOf<String, String>()

    fun setTransientOverride(key: String, value: String) {
        synchronized(transientOverrides) { transientOverrides[key] = value }
    }

    fun clearTransientOverrides() {
        synchronized(transientOverrides) { transientOverrides.clear() }
    }

    private fun transientOverride(key: String): String? =
        synchronized(transientOverrides) { transientOverrides[key] }

    /** Options owned by dedicated app controls; the store never overrides them. */
    private val appOwnedKeys = setOf(
        "graphics_api",
        "resolution_factor",
        "volume",
        "aspect_ratio",
        "layout_option",
        "swap_screen",
        "use_vsync",
        "use_frame_limit",
        "turbo_limit",
        "custom_textures",
        "audio_output_latency_ms",
        "audio_low_latency"
    )

    /** Core ini section for each option the settings screen can change. */
    private val storedSectionByKey = mapOf(
        "use_cpu_jit" to "Core",
        "cpu_clock_percentage" to "Core",
        "is_new_3ds" to "System",
        "region_value" to "System",
        "language" to "System",
        "apply_region_free_patch" to "System",
        "audio_emulation" to "Audio",
        "enable_audio_stretching" to "Audio",
        "enable_realtime_audio" to "Audio",
        "input_type" to "Audio",
        "use_hw_shader" to "Renderer",
        "use_shader_jit" to "Renderer",
        "shaders_accurate_mul" to "Renderer",
        "use_disk_shader_cache" to "Renderer",
        "use_skip_duplicate_frames" to "Renderer",
        "simulate_3ds_gpu_timings" to "Renderer",
        "delay_game_render_thread_us" to "Renderer",
        "texture_filter" to "Renderer",
        "texture_sampling" to "Renderer",
        "motion_device" to "Controls",
        "touch_device" to "Controls",
        "udp_pad_index" to "Controls",
        "udp_input_address" to "Controls",
        "udp_input_port" to "Controls"
    )

    @Synchronized
    fun apply(values: Values) {
        lastApplied = values
        val root = CoreRuntime.userDirectory()
        if (root.isBlank()) return
        // The core reads its settings from <user dir>/config/config.ini.
        val configDir = File(root, CONFIG_DIR)
        val configFile = File(configDir, CONFIG_FILE_NAME)
        // Start from the core's own default file so nothing is lost when the
        // user has never opened the settings screen.
        if (!configFile.isFile) {
            val _ = runCatching { EmuCoreNative.createConfigFile() }
        }
        val existing = runCatching {
            if (configFile.isFile) configFile.readText() else ""
        }.getOrDefault("")

        val overrides = linkedMapOf<String, LinkedHashMap<String, String>>()
        fun put(section: String, key: String, value: String) {
            overrides.getOrPut(section) { linkedMapOf() }[key] = value
        }

        put("Core", "use_cpu_jit", "true")
        put("Core", "cpu_clock_percentage", "100")
        put(
            "Renderer",
            "graphics_api",
            RendererDefaults.coreRendererName(RendererDefaults.toCoreRenderer(values.renderer))
        )
        put(
            "Renderer",
            "resolution_factor",
            Math.round(values.resolutionFactor).coerceIn(1, 10).toString()
        )
        put("Renderer", "use_hw_shader", "true")
        put("Renderer", "use_shader_jit", "true")
        put("Renderer", "use_disk_shader_cache", "true")
        put("Renderer", "use_vsync", values.vSyncEnabled.toString())
        put("Renderer", "use_frame_limit", values.frameLimitEnabled.toString())
        put("Renderer", "frame_limit", "100")
        val turboPercent = Math.round(values.fastForwardSpeed.coerceIn(1f, 5f) * 100f).coerceIn(100, 500)
        put("Renderer", "turbo_limit", turboPercent.toString())
        put("Renderer", "async_shader_compilation", "true")
        put("Renderer", "spirv_shader_gen", "true")
        // Per-title compatibility defaults. A global user choice wins; a
        // per-game core-option override is applied after this block.
        put(
            "Renderer",
            "simulate_3ds_gpu_timings",
            CoreOptionStore.value("simulate_3ds_gpu_timings")
                ?: values.simulate3dsGpuTimings.toString()
        )
        put(
            "Renderer",
            "delay_game_render_thread_us",
            CoreOptionStore.value("delay_game_render_thread_us")
                ?: values.delayGameRenderThreadUs.coerceIn(0, 65_000).toString()
        )
        put("Utility", "custom_textures", values.customTextures.toString())
        put(
            "Layout",
            "layout_option",
            (values.layoutOption.takeIf { it >= 0 }?.toString()
                ?: transientOverride("layout_option")
                ?: CoreOptionStore.value("layout_option") ?: "0")
        )
        put(
            "Layout",
            "swap_screen",
            resolveScreenSwapConfig(values.swapScreens, transientOverride("swap_screen"),
                CoreOptionStore.value("swap_screen")).toString()
        )
        put("Layout", "aspect_ratio", aspectRatioValue(values.aspectRatio))
        put("Layout", "upright_screen", "false")
        val volumeFloat = if (values.audioMuted) 0f else (values.audioVolume.coerceIn(0, 100) / 100f)
        put("Audio", "volume", String.format(java.util.Locale.US, "%.2f", volumeFloat))
        put(
            "Audio",
            "enable_audio_stretching",
            // Off like upstream: stretching buffers tens of milliseconds of sound.
            CoreOptionStore.value("enable_audio_stretching") ?: "false"
        )
        put("Audio", "audio_output_latency_ms",
            AudioDefaults.coerceOutputLatencyMs(values.audioOutputLatencyMs).toString())
        put("Audio", "audio_low_latency", values.audioMinimalOutputLatency.toString())
        put("System", "is_new_3ds", "true")
        put("System", "region_value", "-1")
        put("Data Storage", "use_virtual_sd", "true")
        CameraSettingsStore.coreValues().forEach { (key, value) -> put("Camera", key, value) }
        put("Miscellaneous", "check_for_update_on_start", "false")

        // User-chosen core options from the settings screen reach the ini for
        // every key the app does not own through a dedicated control.
        CoreOptionStore.persistedEntries().forEach { (key, value) ->
            if (key in appOwnedKeys) return@forEach
            val section = storedSectionByKey[key] ?: return@forEach
            overrides.getOrPut(section) { linkedMapOf() }[key] = value
        }

        // Per-game options win for the running session only.
        synchronized(transientOverrides) {
            transientOverrides.forEach { (key, value) ->
                if (key in appOwnedKeys) return@forEach
                val section = storedSectionByKey[key] ?: return@forEach
                overrides.getOrPut(section) { linkedMapOf() }[key] = value
            }
        }

        val merged = mergeSectionValues(existing, overrides)
        val _ = runCatching {
            configDir.mkdirs()
            // The core rereads this file while it runs: it must never see half of it.
            if (merged != existing || !configFile.isFile) {
                configFile.replaceAtomically { it.write(merged.toByteArray(Charsets.UTF_8)) }
            }
            // Older builds wrote an unused copy in the user root; drop it.
            File(root, CONFIG_FILE_NAME).takeIf { it.isFile }?.delete()
        }
        val _ = runCatching { EmuCoreNative.reloadSettings() }
        setShaderChain(values.shaderChainEnabled, values.shaderChainPreset)
    }

    /** Changes values of the running session and hands them to the core at once. */
    @Synchronized
    fun update(change: (Values) -> Values) {
        val current = lastApplied ?: return
        val next = change(current)
        if (next == current) return
        runCatching { apply(next) }
            .onFailure { Log.w(TAG, "Unable to update the core config", it) }
    }

    /** Notes a choice the core already has, so that the next write does not undo it. */
    @Synchronized
    fun remember(change: (Values) -> Values) {
        lastApplied = lastApplied?.let(change)
    }

    /** Rewrites the core config after a runtime option change. */
    @Synchronized
    fun reapply() {
        val values = lastApplied ?: return
        runCatching { apply(values) }
            .onFailure { Log.w(TAG, "Unable to reapply the core config", it) }
    }

    /** EmuCoreD aspect choice -> core aspect ratio value. */
    private fun aspectRatioValue(appValue: Int): String = when (appValue) {
        2 -> "2"    // 4:3
        3 -> "1"    // 16:9
        0 -> "5"    // stretch
        else -> "0" // default / auto
    }

    /**
     * Stores the RetroArch shader choice and hands it to the core, which runs
     * the preset over both screens from its next frame on.
     */
    fun setShaderChain(enabled: Boolean, presetPath: String) {
        enabledFlag = enabled && presetPath.isNotBlank()
        presetPathValue = presetPath.trim()
        remember { it.copy(shaderChainEnabled = enabledFlag, shaderChainPreset = presetPathValue) }
        runCatching {
            EmuCoreNative.setShaderPreset(if (enabledFlag) presetPathValue else "")
        }.onFailure { Log.w(TAG, "Unable to apply the shader chain", it) }
        CoreRuntime.redrawWhilePaused()
    }

    fun shaderChainEnabled(): Boolean = enabledFlag

    fun shaderChainPresetPath(): String = presetPathValue

    @Volatile
    private var enabledFlag: Boolean = false

    @Volatile
    private var presetPathValue: String = ""

    /**
     * Rewrites the values of [overrides] inside [existing], keeping every other
     * key and comment untouched, and appends sections that are missing.
     */
    private fun mergeSectionValues(
        existing: String,
        overrides: Map<String, Map<String, String>>
    ): String {
        val lines = existing.lines().toMutableList()

        // Section positions are resolved against the current line list: earlier
        // insertions shift every following index.
        fun findSectionStart(name: String): Int {
            lines.forEachIndexed { index, line ->
                val header = line.trim()
                if (header.length >= 2 && header.startsWith("[") && header.endsWith("]") &&
                    header.substring(1, header.length - 1) == name
                ) {
                    return index
                }
            }
            return -1
        }

        overrides.forEach { (section, values) ->
            val start = findSectionStart(section)
            if (start < 0) {
                if (lines.isNotEmpty() && lines.last().isNotBlank()) lines.add("")
                lines.add("[$section]")
                values.forEach { (key, value) -> lines.add("$key = $value") }
                return@forEach
            }
            var end = lines.size
            for (index in start + 1 until lines.size) {
                val header = lines[index].trim()
                if (header.startsWith("[") && header.endsWith("]")) {
                    end = index
                    break
                }
            }
            val existingKeys = HashMap<String, Int>()
            for (index in start + 1 until end) {
                val line = lines[index]
                val eq = line.indexOf('=')
                if (eq <= 0) continue
                val key = line.substring(0, eq).trim()
                if (!existingKeys.containsKey(key)) existingKeys[key] = index
            }
            values.forEach { (key, value) ->
                val at = existingKeys[key]
                if (at != null) {
                    lines[at] = "$key = $value"
                } else {
                    // Keep the insertion inside the section: inserting at the
                    // same index would walk the key out of its section.
                    lines.add(end, "$key = $value")
                    end++
                }
            }
        }
        return lines.joinToString("\n")
    }
}
