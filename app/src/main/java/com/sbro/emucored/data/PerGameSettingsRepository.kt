// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.data

import android.content.Context
import android.util.Log
import java.util.concurrent.ConcurrentHashMap
import com.sbro.emucored.core.AudioDefaults
import com.sbro.emucored.core.EmulatorBridge
import com.sbro.emucored.core.EmulatorStorage
import com.sbro.emucored.core.PlatformUiCapabilities
import com.sbro.emucored.core.RendererDefaults
import com.sbro.emucored.core.UPSCALE_DEFAULT
import com.sbro.emucored.core.normalizeUpscale
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.nio.file.Files
import java.nio.file.StandardCopyOption

data class PerGameSettings(
    val gameKey: String,
    val gameTitle: String,
    val gameSerial: String? = null,
    val gamePlatform: GamePlatform? = null,
    val renderer: Int = EmulatorBridge.AUTO_RENDERER,
    val mediatekAngleOpenGl: Boolean = false,
    val upscaleMultiplier: Float = UPSCALE_DEFAULT,
    val aspectRatio: Int = 1,
    val swapScreens: Boolean? = null,
    /** The swap of a DS game. It used to be [swapScreens], where "not swapped" had the touchscreen above. */
    val dsSwapScreens: Boolean? = null,
    val displayCrop: DisplayCrop = DisplayCrop.None,
    val showFps: Boolean = false,
    val fpsOverlayMode: Int = AppPreferences.FPS_OVERLAY_MODE_DETAILED,
    val racingMode: Boolean = false,
    val stickyButtons: Set<String> = emptySet(),
    val touchscreenLeftStick: Boolean = AppPreferences.DEFAULT_TOUCHSCREEN_LEFT_STICK,
    val touchscreenLeftStickSensitivity: Int = AppPreferences.DEFAULT_TOUCHSCREEN_LEFT_STICK_SENSITIVITY,
    val touchscreenRightStick: Boolean = AppPreferences.DEFAULT_TOUCHSCREEN_RIGHT_STICK,
    val touchscreenRightStickSensitivity: Int = AppPreferences.DEFAULT_TOUCHSCREEN_RIGHT_STICK_SENSITIVITY,
    val touchHaptics: Boolean = false,
    val touchHapticsPreset: Int = AppPreferences.DEFAULT_TOUCH_HAPTICS_PRESET,
    val gyroMode: Int = AppPreferences.GYRO_MODE_OFF,
    val gyroSensitivity: Int = AppPreferences.DEFAULT_GYRO_SENSITIVITY,
    val gyroSmoothing: Int = AppPreferences.DEFAULT_GYRO_SMOOTHING,
    val gyroInvertX: Boolean = false,
    val gyroInvertY: Boolean = false,
    val gamepadRightStickUpToR2: Boolean = false,
    val gamepadRightStickDownToL2: Boolean = false,
    val gamepadButtonHaptics: Boolean = false,
    val gamepadStickDeadzone: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_DEADZONE,
    val gamepadLeftStickSensitivity: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_SENSITIVITY,
    val gamepadRightStickSensitivity: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_SENSITIVITY,
    val gamepadLeftStickNegativeDeadzone: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE,
    val gamepadRightStickNegativeDeadzone: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE,
    val gamepadLeftStickAntiDeadzone: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE,
    val gamepadRightStickAntiDeadzone: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE,
    val gamepadLeftStickCurve: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_CURVE,
    val gamepadRightStickCurve: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_CURVE,
    val gamepadBindingsByPad: Map<Int, Map<String, Int>> = emptyMap(),
    /** Null means this game inherits the global keyboard/mouse configuration. */
    val keyboardMouse: KeyboardMouseSettings? = null,
    val autoSaveOnExit: Boolean = false,
    val autoLoadOnStart: Boolean = false,
    val enableCheats: Boolean = false,
    val frameSkip: Int = 0,
    val frameLimitEnabled: Boolean = true,
    val targetFps: Int = 0,
    val shaderChainOverrideEnabled: Boolean? = null,
    val shaderChainPreset: String = "",
    val touchControlVisualStyle: TouchControlVisualStyle? = null,
    val touchControlPressEffect: TouchControlPressEffect? = null,
    val touchControlsLayout: TouchControlsLayoutProfile? = null,
    val customTouchControls: CustomTouchControlLibrary? = null,
    val audioVolume: Int = AudioDefaults.VOLUME_DEFAULT,
    val audioMuted: Boolean = false,
    val audioOutputLatencyMs: Int = AudioDefaults.OUTPUT_LATENCY_MS_DEFAULT,
    val audioMinimalOutputLatency: Boolean = AudioDefaults.MINIMAL_OUTPUT_LATENCY_DEFAULT,
    /** Per-game core option overrides. Keys are validated against the selected engine before launch. */
    val coreOptions: Map<String, String> = emptyMap(),
    /** Sparse interface overrides (overlay, FPS overlay, auto-save); null = the game follows the app settings. */
    val interfaceSettings: PerGameInterfaceSettings? = null,
    val providedKeys: Set<String>? = null,
    val updatedAt: Long = System.currentTimeMillis()
)

internal data class ResolvedShaderChain(
    val enabled: Boolean,
    val preset: String
)

internal fun PerGameSettings.resolveShaderChain(
    globalEnabled: Boolean,
    globalPreset: String
): ResolvedShaderChain {
    val preset = when (shaderChainOverrideEnabled) {
        null -> globalPreset
        false -> ""
        true -> shaderChainPreset
    }.trim()
    val requestedEnabled = shaderChainOverrideEnabled ?: globalEnabled
    return ResolvedShaderChain(
        enabled = requestedEnabled && preset.isNotEmpty(),
        preset = preset.takeIf { requestedEnabled }.orEmpty()
    )
}

data class TouchControlsLayoutProfile(
    val dpadOffset: Pair<Float, Float> = AppPreferences.DEFAULT_DPAD_OFFSET_X to AppPreferences.DEFAULT_DPAD_OFFSET_Y,
    val lstickOffset: Pair<Float, Float> = AppPreferences.DEFAULT_LSTICK_OFFSET_X to AppPreferences.DEFAULT_LSTICK_OFFSET_Y,
    val rstickOffset: Pair<Float, Float> = AppPreferences.DEFAULT_RSTICK_OFFSET_X to AppPreferences.DEFAULT_RSTICK_OFFSET_Y,
    val actionOffset: Pair<Float, Float> = AppPreferences.DEFAULT_ACTION_OFFSET_X to AppPreferences.DEFAULT_ACTION_OFFSET_Y,
    val lbtnOffset: Pair<Float, Float> = AppPreferences.DEFAULT_LBTN_OFFSET_X to AppPreferences.DEFAULT_LBTN_OFFSET_Y,
    val rbtnOffset: Pair<Float, Float> = AppPreferences.DEFAULT_RBTN_OFFSET_X to AppPreferences.DEFAULT_RBTN_OFFSET_Y,
    val centerOffset: Pair<Float, Float> = AppPreferences.DEFAULT_CENTER_OFFSET_X to AppPreferences.DEFAULT_CENTER_OFFSET_Y,
    val stickScale: Int = 100,
    val controlLayouts: Map<String, OverlayControlLayout> = AppPreferences.defaultOverlayControlLayouts()
)

class PerGameSettingsRepository internal constructor(
    private val file: File,
    private val parse: (JSONObject) -> PerGameSettings = JSONObject::toPerGameSettings
) {
    constructor(context: Context) : this(File(EmulatorStorage.appStateDir(context), "per-game-settings.json"))

    /**
     * What the file holds: the profiles this version can read, and the raw records it cannot.
     * Raw records are written back untouched, so one odd profile never costs the others.
     */
    private class Contents(val profiles: List<PerGameSettings>, val unreadable: List<Any>)

    /** The last content read and the time and size of the file it came from; guarded by [fileLock]. */
    private var loaded: Pair<Pair<Long, Long>, Contents>? = null

    private val fileLock = locks.computeIfAbsent(file.canonicalPath) { Any() }

    fun get(gameKey: String): PerGameSettings? = getAll().firstOrNull { it.gameKey == gameKey }
    fun getAll(): List<PerGameSettings> = synchronized(fileLock) { load()?.profiles.orEmpty() }

    fun save(settings: PerGameSettings) = edit { contents -> contents.with(settings) }

    /** Reads and writes [gameKey]'s profile as one step; null from [change] writes nothing. */
    fun update(gameKey: String, change: (PerGameSettings?) -> PerGameSettings?) = edit { contents ->
        change(contents.profiles.firstOrNull { it.gameKey == gameKey })?.let { contents.with(it) }
    }

    private fun Contents.with(settings: PerGameSettings): Contents? {
        // The game's own record may be one of the unreadable ones: this save replaces it.
        val (replaced, kept) = unreadable.partition { it.gameKeyOrNull() == settings.gameKey }
        if (replaced.isNotEmpty() && !setAside()) return null
        return Contents(
            profiles.filterNot { it.gameKey == settings.gameKey } +
                settings.copy(updatedAt = System.currentTimeMillis()),
            kept
        )
    }

    fun delete(gameKey: String) = edit { contents ->
        Contents(
            contents.profiles.filterNot { it.gameKey == gameKey },
            contents.unreadable.filterNot { it.gameKeyOrNull() == gameKey }
        )
    }

    fun deleteAll() = synchronized(fileLock) {
        restoreLegacyBackup()
        writeAll(Contents(emptyList(), emptyList()))
    }

    fun exportJson(): JSONObject = synchronized(fileLock) {
        JSONObject().put("profiles", JSONArray().apply { getAll().forEach { put(it.toJson()) } })
    }

    fun importJson(json: JSONObject) = synchronized(fileLock) {
        val profiles = requireNotNull(json.optJSONArray("profiles")) { "Not a game profiles backup" }
        val seen = HashSet<String>()
        val items = buildList {
            for (index in 0 until profiles.length()) {
                val item = requireNotNull(profiles.optJSONObject(index)) { "Invalid profile record" }
                val profile = parse(item)
                require(profile.gameKey.isNotBlank() && seen.add(profile.gameKey)) { "Invalid or duplicate game identity" }
                add(profile)
            }
        }
        restoreLegacyBackup()
        writeAll(Contents(items, emptyList()))
    }

    /** Applies [change] to what is on disk; a null result, or a file that cannot be read now, writes nothing. */
    private fun edit(change: (Contents) -> Contents?) = synchronized(fileLock) {
        val current = load() ?: run {
            // The content itself is damaged: keep it next to the new file. A file that could not
            // even be opened may be fine a moment later, so it is never overwritten.
            if (!setAside()) {
                Log.w(TAG, "game profiles are unreadable right now; keeping the file as it is")
                return@synchronized
            }
            Contents(emptyList(), emptyList())
        }
        change(current)?.let(::writeAll)
        Unit
    }

    /** Null when the file exists but cannot be read or is not a profiles document. */
    private fun load(): Contents? {
        restoreLegacyBackup()
        if (!file.exists()) return Contents(emptyList(), emptyList())
        val stamp = file.lastModified() to file.length()
        loaded?.takeIf { it.first == stamp }?.let { return it.second }
        return parseFile()?.also { loaded = stamp to it }
    }

    private fun parseFile(): Contents? {
        val profiles = runCatching {
            JSONObject(file.readText(Charsets.UTF_8)).let { root ->
                if (root.has("profiles")) root.getJSONArray("profiles") else JSONArray()
            }
        }.getOrElse { error ->
            Log.w(TAG, "cannot read game profiles", error)
            return null
        }
        val readable = ArrayList<PerGameSettings>(profiles.length())
        val unreadable = ArrayList<Any>()
        for (index in 0 until profiles.length()) {
            val raw = profiles.opt(index) ?: continue
            val profile = (raw as? JSONObject)?.let { item ->
                runCatching { parse(item) }
                    .onFailure { Log.w(TAG, "skipping an unreadable game profile", it) }
                    .getOrNull()
            }
            if (profile != null) readable += profile else unreadable += raw
        }
        return Contents(readable, unreadable)
    }

    private fun writeAll(contents: Contents) {
        check(file.parentFile?.let { it.isDirectory || it.mkdirs() } == true)
        val records = JSONArray().apply {
            contents.profiles.sortedBy { it.gameTitle.lowercase() }.forEach { put(it.toJson()) }
            contents.unreadable.forEach { put(it) }
        }
        val text = JSONObject().put("profiles", records).toString(2)
        // Same writer as EmuCoreX: one atomic rename that also replaces an existing file on
        // every host.
        file.replaceAtomically { it.write(text.toByteArray(Charsets.UTF_8)) }
    }

    /** Builds before the atomic rename left a ".bak" while a write was unfinished; it is the good copy. */
    private fun restoreLegacyBackup() {
        val backup = File(file.path + ".bak")
        if (!backup.exists()) return
        val _ = runCatching { Files.move(backup.toPath(), file.toPath(), StandardCopyOption.REPLACE_EXISTING) }
            .onFailure { Log.w(TAG, "cannot restore the game profiles backup", it) }
    }

    /** Copies the current file to "….broken-<time>", keeping the newest [KEPT_BROKEN_COPIES]. */
    private fun setAside(): Boolean = runCatching {
        val prefix = "${file.name}.broken-"
        file.copyTo(File(file.parentFile, prefix + System.currentTimeMillis()), overwrite = true)
        file.parentFile?.listFiles { candidate -> candidate.name.startsWith(prefix) }
            ?.sortedByDescending(File::getName)
            ?.drop(KEPT_BROKEN_COPIES)
            ?.forEach { it.delete() }
    }.onFailure { Log.w(TAG, "cannot copy the damaged game profiles", it) }.isSuccess

    private fun Any.gameKeyOrNull(): String? = (this as? JSONObject)?.optString("gameKey")?.takeIf(String::isNotBlank)

    private companion object {
        const val TAG = "PerGameSettings"
        const val KEPT_BROKEN_COPIES = 3
        val locks = ConcurrentHashMap<String, Any>()
    }
}

internal fun JSONObject.toPerGameSettings(): PerGameSettings {
    val providedKeys = keys().asSequence().toSet()
    val platform = optString("gamePlatform").takeIf(String::isNotBlank)
        ?.let { runCatching { GamePlatform.valueOf(it) }.getOrNull() }
        ?: GamePlatform.forPath(optString("gameKey"))
    return PerGameSettings(
        gameKey = optString("gameKey"),
        gameTitle = optString("gameTitle"),
        gameSerial = optString("gameSerial").takeIf { it.isNotBlank() },
        gamePlatform = platform,
        renderer = sanitizeRendererValue(optInt("renderer", RendererDefaults.AUTO), optString("gameKey"), platform),
        mediatekAngleOpenGl = optBoolean("mediatekAngleOpenGl", false),
        upscaleMultiplier = readUpscaleMultiplier(),
        aspectRatio = optInt("aspectRatio", 1).let(::sanitizeAspectRatioValue),
        swapScreens = if (has("swapScreens")) optBoolean("swapScreens") else null,
        dsSwapScreens = if (has("dsSwapScreens")) optBoolean("dsSwapScreens") else null,
        displayCrop = optJSONObject("displayCrop")?.let { crop ->
            DisplayCrop(
                left = crop.optInt("left", 0),
                top = crop.optInt("top", 0),
                right = crop.optInt("right", 0),
                bottom = crop.optInt("bottom", 0)
            ).sanitized()
        } ?: DisplayCrop.None,
        showFps = optBoolean("showFps", false),
        fpsOverlayMode = optInt("fpsOverlayMode", AppPreferences.FPS_OVERLAY_MODE_DETAILED),
        racingMode = optBoolean("racingMode", false),
        stickyButtons = optJSONArray("stickyButtons")?.let { array ->
            (0 until array.length()).mapNotNull { index ->
                (array.opt(index) as? String)?.takeIf { it.isNotBlank() }
            }.toSet()
        } ?: emptySet(),
        touchscreenLeftStick = optBoolean(
            "touchscreenLeftStick",
            AppPreferences.DEFAULT_TOUCHSCREEN_LEFT_STICK
        ),
        touchscreenLeftStickSensitivity = optInt(
            "touchscreenLeftStickSensitivity",
            AppPreferences.DEFAULT_TOUCHSCREEN_LEFT_STICK_SENSITIVITY
        ).coerceIn(
            AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN,
            AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX
        ),
        touchscreenRightStick = optBoolean(
            "touchscreenRightStick",
            AppPreferences.DEFAULT_TOUCHSCREEN_RIGHT_STICK
        ),
        touchscreenRightStickSensitivity = optInt(
            "touchscreenRightStickSensitivity",
            AppPreferences.DEFAULT_TOUCHSCREEN_RIGHT_STICK_SENSITIVITY
        ).coerceIn(
            AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN,
            AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX
        ),
        touchHaptics = optBoolean("touchHaptics", false),
        touchHapticsPreset = optInt("touchHapticsPreset", AppPreferences.DEFAULT_TOUCH_HAPTICS_PRESET)
            .coerceIn(AppPreferences.TOUCH_HAPTICS_PRESET_SOFT, AppPreferences.TOUCH_HAPTICS_PRESET_STRONG),
        gyroMode = optInt("gyroMode", AppPreferences.GYRO_MODE_OFF).coerceIn(AppPreferences.GYRO_MODE_OFF, AppPreferences.GYRO_MODE_STEERING),
        gyroSensitivity = optInt("gyroSensitivity", AppPreferences.DEFAULT_GYRO_SENSITIVITY).coerceIn(25, 300),
        gyroSmoothing = optInt("gyroSmoothing", AppPreferences.DEFAULT_GYRO_SMOOTHING).coerceIn(0, 90),
        gyroInvertX = optBoolean("gyroInvertX", false),
        gyroInvertY = optBoolean("gyroInvertY", false),
        gamepadRightStickUpToR2 = optBoolean("gamepadRightStickUpToR2", false),
        gamepadRightStickDownToL2 = optBoolean("gamepadRightStickDownToL2", false),
        gamepadButtonHaptics = optBoolean("gamepadButtonHaptics", false),
        gamepadStickDeadzone = optInt("gamepadStickDeadzone", AppPreferences.DEFAULT_GAMEPAD_STICK_DEADZONE)
            .coerceIn(0, 35),
        gamepadLeftStickSensitivity = optInt("gamepadLeftStickSensitivity", AppPreferences.DEFAULT_GAMEPAD_STICK_SENSITIVITY)
            .coerceIn(50, 200),
        gamepadRightStickSensitivity = optInt("gamepadRightStickSensitivity", AppPreferences.DEFAULT_GAMEPAD_STICK_SENSITIVITY)
            .coerceIn(50, 200),
        gamepadLeftStickNegativeDeadzone = optInt(
            "gamepadLeftStickNegativeDeadzone",
            AppPreferences.DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE
        ).coerceIn(0, AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX),
        gamepadRightStickNegativeDeadzone = optInt(
            "gamepadRightStickNegativeDeadzone",
            AppPreferences.DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE
        ).coerceIn(0, AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX),
        gamepadLeftStickAntiDeadzone = optInt(
            "gamepadLeftStickAntiDeadzone",
            AppPreferences.DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE
        ).coerceIn(0, AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX),
        gamepadRightStickAntiDeadzone = optInt(
            "gamepadRightStickAntiDeadzone",
            AppPreferences.DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE
        ).coerceIn(0, AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX),
        gamepadLeftStickCurve = optInt(
            "gamepadLeftStickCurve",
            AppPreferences.DEFAULT_GAMEPAD_STICK_CURVE
        ).coerceIn(AppPreferences.GAMEPAD_STICK_CURVE_MIN, AppPreferences.GAMEPAD_STICK_CURVE_MAX),
        gamepadRightStickCurve = optInt(
            "gamepadRightStickCurve",
            AppPreferences.DEFAULT_GAMEPAD_STICK_CURVE
        ).coerceIn(AppPreferences.GAMEPAD_STICK_CURVE_MIN, AppPreferences.GAMEPAD_STICK_CURVE_MAX),
        gamepadBindingsByPad = decodeGamepadBindingsByPerGameJson(optJSONObject("gamepadBindingsByPad")),
        keyboardMouse = KeyboardMouseSettingsCodec.decode(optJSONObject("keyboardMouse")),
        autoSaveOnExit = optBoolean("autoSaveOnExit", false),
        autoLoadOnStart = optBoolean("autoLoadOnStart", false),
        enableCheats = optBoolean("enableCheats", false),
        frameSkip = optInt("frameSkip", 0).coerceIn(0, 4),
        frameLimitEnabled = optBoolean("frameLimitEnabled", true),
        targetFps = optInt("targetFps", 0).let { if (it <= 0) 0 else it.coerceIn(20, 120) },
        shaderChainOverrideEnabled = if (has("shaderChainOverrideEnabled")) {
            optBoolean("shaderChainOverrideEnabled", false)
        } else {
            null
        },
        shaderChainPreset = optString("shaderChainPreset").trim(),
        touchControlVisualStyle = if (has("touchControlVisualStyle")) {
            TouchControlVisualStyle.fromPreference(optInt("touchControlVisualStyle"))
        } else {
            null
        },
        touchControlPressEffect = if (has("touchControlPressEffect")) {
            TouchControlPressEffect.fromPreference(optInt("touchControlPressEffect"))
        } else {
            null
        },
        touchControlsLayout = optJSONObject("touchControlsLayout")?.toTouchControlsLayoutProfile(),
        customTouchControls = CustomTouchControlLibrary.decodeOrNull(
            optString("customTouchControls")
        ),
        audioVolume = optInt("audioVolume", AudioDefaults.VOLUME_DEFAULT)
            .coerceIn(AudioDefaults.VOLUME_MIN, AudioDefaults.VOLUME_MAX),
        audioMuted = optBoolean("audioMuted", false),
        audioOutputLatencyMs = AudioDefaults.coerceOutputLatencyMs(
            optInt("audioOutputLatencyMs", AudioDefaults.OUTPUT_LATENCY_MS_DEFAULT)
        ),
        audioMinimalOutputLatency = optBoolean(
            "audioMinimalOutputLatency",
            AudioDefaults.MINIMAL_OUTPUT_LATENCY_DEFAULT
        ),
        coreOptions = optJSONObject("coreOptions")?.let { obj ->
            buildMap {
                obj.keys().forEach { optionKey ->
                    obj.optString(optionKey).takeIf { it.isNotBlank() }?.let {
                        put(com.sbro.emucored.core.platform.CoreOptionSchema.currentKey(optionKey),
                            com.sbro.emucored.core.N3dsCoreOptions.currentValue(optionKey, it))
                    }
                }
            }
        } ?: emptyMap(),
        interfaceSettings = optJSONObject("interfaceSettings")?.let { json ->
            runCatching { PerGameInterfaceSettings.decode(json.toString()) }.getOrNull()
        }?.takeIf { it.providedKeys.isNotEmpty() },
        providedKeys = providedKeys,
        updatedAt = optLong("updatedAt", System.currentTimeMillis())
    )
}

internal fun PerGameSettings.toJson(): JSONObject {
    return JSONObject().apply {
        put("gameKey", gameKey)
        put("gameTitle", gameTitle)
        put("gameSerial", gameSerial)
        gamePlatform?.let { put("gamePlatform", it.name) }
        val keys = providedKeys
        fun shouldWrite(key: String): Boolean = keys == null || key in keys
        if (shouldWrite("renderer")) put("renderer", sanitizeRendererValue(renderer, gameKey, gamePlatform))
        if (shouldWrite("mediatekAngleOpenGl")) put("mediatekAngleOpenGl", mediatekAngleOpenGl)
        if (shouldWrite("upscaleMultiplier")) put("upscaleMultiplier", upscaleMultiplier.toDouble())
        if (shouldWrite("aspectRatio")) put("aspectRatio", sanitizeAspectRatioValue(aspectRatio))
        if (shouldWrite("swapScreens") && swapScreens != null) put("swapScreens", swapScreens)
        if (shouldWrite("dsSwapScreens") && dsSwapScreens != null) put("dsSwapScreens", dsSwapScreens)
        if (shouldWrite("displayCrop")) put("displayCrop", JSONObject().apply {
            val crop = displayCrop.sanitized()
            put("left", crop.left)
            put("top", crop.top)
            put("right", crop.right)
            put("bottom", crop.bottom)
        })
        if (shouldWrite("showFps")) put("showFps", showFps)
        if (shouldWrite("fpsOverlayMode")) put("fpsOverlayMode", fpsOverlayMode)
        if (shouldWrite("racingMode")) put("racingMode", racingMode)
        if (shouldWrite("stickyButtons")) put("stickyButtons", JSONArray(stickyButtons.sorted()))
        if (shouldWrite("touchscreenLeftStick")) put("touchscreenLeftStick", touchscreenLeftStick)
        if (shouldWrite("touchscreenLeftStickSensitivity")) {
            put("touchscreenLeftStickSensitivity", touchscreenLeftStickSensitivity)
        }
        if (shouldWrite("touchscreenRightStick")) put("touchscreenRightStick", touchscreenRightStick)
        if (shouldWrite("touchscreenRightStickSensitivity")) {
            put("touchscreenRightStickSensitivity", touchscreenRightStickSensitivity)
        }
        if (shouldWrite("touchHaptics")) put("touchHaptics", touchHaptics)
        if (shouldWrite("touchHapticsPreset")) put("touchHapticsPreset", touchHapticsPreset)
        if (shouldWrite("gyroMode")) put("gyroMode", gyroMode)
        if (shouldWrite("gyroSensitivity")) put("gyroSensitivity", gyroSensitivity)
        if (shouldWrite("gyroSmoothing")) put("gyroSmoothing", gyroSmoothing)
        if (shouldWrite("gyroInvertX")) put("gyroInvertX", gyroInvertX)
        if (shouldWrite("gyroInvertY")) put("gyroInvertY", gyroInvertY)
        if (shouldWrite("gamepadRightStickUpToR2")) put("gamepadRightStickUpToR2", gamepadRightStickUpToR2)
        if (shouldWrite("gamepadRightStickDownToL2")) put("gamepadRightStickDownToL2", gamepadRightStickDownToL2)
        if (shouldWrite("gamepadButtonHaptics")) put("gamepadButtonHaptics", gamepadButtonHaptics)
        if (shouldWrite("gamepadStickDeadzone")) put("gamepadStickDeadzone", gamepadStickDeadzone.coerceIn(0, 35))
        if (shouldWrite("gamepadLeftStickSensitivity")) put("gamepadLeftStickSensitivity", gamepadLeftStickSensitivity.coerceIn(50, 200))
        if (shouldWrite("gamepadRightStickSensitivity")) put("gamepadRightStickSensitivity", gamepadRightStickSensitivity.coerceIn(50, 200))
        if (shouldWrite("gamepadLeftStickNegativeDeadzone")) put(
            "gamepadLeftStickNegativeDeadzone",
            gamepadLeftStickNegativeDeadzone.coerceIn(0, AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX)
        )
        if (shouldWrite("gamepadRightStickNegativeDeadzone")) put(
            "gamepadRightStickNegativeDeadzone",
            gamepadRightStickNegativeDeadzone.coerceIn(0, AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX)
        )
        if (shouldWrite("gamepadLeftStickAntiDeadzone")) put(
            "gamepadLeftStickAntiDeadzone",
            gamepadLeftStickAntiDeadzone.coerceIn(0, AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX)
        )
        if (shouldWrite("gamepadRightStickAntiDeadzone")) put(
            "gamepadRightStickAntiDeadzone",
            gamepadRightStickAntiDeadzone.coerceIn(0, AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX)
        )
        if (shouldWrite("gamepadLeftStickCurve")) put(
            "gamepadLeftStickCurve",
            gamepadLeftStickCurve.coerceIn(AppPreferences.GAMEPAD_STICK_CURVE_MIN, AppPreferences.GAMEPAD_STICK_CURVE_MAX)
        )
        if (shouldWrite("gamepadRightStickCurve")) put(
            "gamepadRightStickCurve",
            gamepadRightStickCurve.coerceIn(AppPreferences.GAMEPAD_STICK_CURVE_MIN, AppPreferences.GAMEPAD_STICK_CURVE_MAX)
        )
        // Named on purpose and empty: the game's buttons were cleared, the common ones must not return.
        if (shouldWrite("gamepadBindingsByPad") && (keys != null || gamepadBindingsByPad.isNotEmpty())) {
            put("gamepadBindingsByPad", encodeGamepadBindingsPerGameJson(gamepadBindingsByPad))
        }
        if (shouldWrite("keyboardMouse") && keyboardMouse != null) {
            put("keyboardMouse", KeyboardMouseSettingsCodec.encode(keyboardMouse))
        }
        if (shouldWrite("autoSaveOnExit")) put("autoSaveOnExit", autoSaveOnExit)
        if (shouldWrite("autoLoadOnStart")) put("autoLoadOnStart", autoLoadOnStart)
        if (shouldWrite("enableCheats")) put("enableCheats", enableCheats)
        if (shouldWrite("frameSkip")) put("frameSkip", frameSkip)
        if (shouldWrite("frameLimitEnabled")) put("frameLimitEnabled", frameLimitEnabled)
        if (shouldWrite("targetFps")) put("targetFps", targetFps)
        shaderChainOverrideEnabled?.let { overrideEnabled ->
            put("shaderChainOverrideEnabled", overrideEnabled)
            put("shaderChainPreset", shaderChainPreset.trim())
        }
        if (shouldWrite("audioVolume")) put("audioVolume", audioVolume)
        if (shouldWrite("audioMuted")) put("audioMuted", audioMuted)
        if (shouldWrite("audioOutputLatencyMs")) put("audioOutputLatencyMs", audioOutputLatencyMs)
        if (shouldWrite("audioMinimalOutputLatency")) put("audioMinimalOutputLatency", audioMinimalOutputLatency)
        if (coreOptions.isNotEmpty()) {
            put("coreOptions", JSONObject().apply {
                coreOptions.forEach { (optionKey, optionValue) -> put(optionKey, optionValue) }
            })
        }
        if (shouldWrite("touchControlVisualStyle")) {
            touchControlVisualStyle?.let { put("touchControlVisualStyle", it.preferenceValue) }
        }
        if (shouldWrite("touchControlPressEffect")) {
            touchControlPressEffect?.let { put("touchControlPressEffect", it.preferenceValue) }
        }
        if (shouldWrite("touchControlsLayout")) touchControlsLayout?.let { put("touchControlsLayout", it.toJson()) }
        if (shouldWrite("customTouchControls")) {
            customTouchControls?.sanitized()?.let { put("customTouchControls", it.encode()) }
        }
        // Nested inside the profile object so cloud sync never gains a new top-level field.
        if (shouldWrite("interfaceSettings")) {
            interfaceSettings?.sanitized()?.takeIf { it.providedKeys.isNotEmpty() }?.let {
                put("interfaceSettings", JSONObject(it.encode()))
            }
        }
        put("updatedAt", updatedAt)
    }
}

internal fun TouchControlsLayoutProfile.toJson(): JSONObject {
    return JSONObject().apply {
        put("dpadOffset", dpadOffset.toJson())
        put("lstickOffset", lstickOffset.toJson())
        put("rstickOffset", rstickOffset.toJson())
        put("actionOffset", actionOffset.toJson())
        put("lbtnOffset", lbtnOffset.toJson())
        put("rbtnOffset", rbtnOffset.toJson())
        put("centerOffset", centerOffset.toJson())
        put(
            "stickScale",
            stickScale.coerceIn(AppPreferences.OVERLAY_CONTROL_SCALE_MIN, AppPreferences.OVERLAY_CONTROL_SCALE_MAX)
        )
        put("controlLayouts", controlLayouts.toJson())
    }
}

internal fun JSONObject.toTouchControlsLayoutProfile(): TouchControlsLayoutProfile {
    val stickScale = optInt("stickScale", AppPreferences.OVERLAY_CONTROL_SCALE_DEFAULT)
        .coerceIn(AppPreferences.OVERLAY_CONTROL_SCALE_MIN, AppPreferences.OVERLAY_CONTROL_SCALE_MAX)
    val layouts = optJSONObject("controlLayouts")
        ?.toOverlayControlLayouts()
        ?.takeIf { it.isNotEmpty() }
        ?: AppPreferences.defaultOverlayControlLayouts(stickScale)
    return TouchControlsLayoutProfile(
        dpadOffset = readOffset("dpadOffset", AppPreferences.DEFAULT_DPAD_OFFSET_X to AppPreferences.DEFAULT_DPAD_OFFSET_Y),
        lstickOffset = readOffset("lstickOffset", AppPreferences.DEFAULT_LSTICK_OFFSET_X to AppPreferences.DEFAULT_LSTICK_OFFSET_Y),
        rstickOffset = readOffset("rstickOffset", AppPreferences.DEFAULT_RSTICK_OFFSET_X to AppPreferences.DEFAULT_RSTICK_OFFSET_Y),
        actionOffset = readOffset("actionOffset", AppPreferences.DEFAULT_ACTION_OFFSET_X to AppPreferences.DEFAULT_ACTION_OFFSET_Y),
        lbtnOffset = readOffset("lbtnOffset", AppPreferences.DEFAULT_LBTN_OFFSET_X to AppPreferences.DEFAULT_LBTN_OFFSET_Y),
        rbtnOffset = readOffset("rbtnOffset", AppPreferences.DEFAULT_RBTN_OFFSET_X to AppPreferences.DEFAULT_RBTN_OFFSET_Y),
        centerOffset = readOffset("centerOffset", AppPreferences.DEFAULT_CENTER_OFFSET_X to AppPreferences.DEFAULT_CENTER_OFFSET_Y),
        stickScale = stickScale,
        controlLayouts = layouts
    )
}

private fun Pair<Float, Float>.toJson(): JSONObject {
    return JSONObject()
        .put("x", first.toDouble())
        .put("y", second.toDouble())
}

private fun JSONObject.readOffset(key: String, fallback: Pair<Float, Float>): Pair<Float, Float> {
    val json = optJSONObject(key) ?: return fallback
    return json.optDouble("x", fallback.first.toDouble()).toFloat() to
        json.optDouble("y", fallback.second.toDouble()).toFloat()
}

private fun Map<String, OverlayControlLayout>.toJson(): JSONObject {
    return JSONObject().apply {
        forEach { (id, layout) ->
            put(id, layout.toJson())
        }
    }
}

private fun JSONObject.toOverlayControlLayouts(): Map<String, OverlayControlLayout> {
    return keys().asSequence().associateWith { id ->
        optJSONObject(id)?.toOverlayControlLayout() ?: OverlayControlLayout()
    }
}

private fun OverlayControlLayout.toJson(): JSONObject {
    return JSONObject()
        .put("offset", offset.toJson())
        .put(
            "scale",
            scale.coerceIn(AppPreferences.OVERLAY_CONTROL_SCALE_MIN, AppPreferences.OVERLAY_CONTROL_SCALE_MAX)
        )
        .put("widthScale", widthScale.coerceIn(100, 240))
        .put(
            "opacity",
            opacity.coerceIn(
                AppPreferences.OVERLAY_CONTROL_OPACITY_MIN,
                AppPreferences.OVERLAY_CONTROL_OPACITY_MAX
            )
        )
        .put("visible", visible)
        .put("surfaceOnly", surfaceOnly)
        .apply {
            secondaryActionId
                ?.takeIf { it in CustomTouchControl.ALLOWED_ACTION_IDS }
                ?.let { put("secondaryActionId", it) }
        }
}

private fun JSONObject.toOverlayControlLayout(): OverlayControlLayout {
    return OverlayControlLayout(
        offset = readOffset("offset", 0f to 0f),
        scale = optInt("scale", AppPreferences.OVERLAY_CONTROL_SCALE_DEFAULT)
            .coerceIn(AppPreferences.OVERLAY_CONTROL_SCALE_MIN, AppPreferences.OVERLAY_CONTROL_SCALE_MAX),
        widthScale = optInt("widthScale", 100).coerceIn(100, 240),
        opacity = optInt("opacity", AppPreferences.OVERLAY_CONTROL_OPACITY_DEFAULT)
            .coerceIn(
                AppPreferences.OVERLAY_CONTROL_OPACITY_MIN,
                AppPreferences.OVERLAY_CONTROL_OPACITY_MAX
            ),
        visible = optBoolean("visible", true),
        surfaceOnly = optBoolean("surfaceOnly", false),
        secondaryActionId = optString("secondaryActionId")
            .takeIf { it in CustomTouchControl.ALLOWED_ACTION_IDS }
    )
}

private fun sanitizeRendererValue(value: Int, gameKey: String, platform: GamePlatform? = null): Int {
    return PlatformUiCapabilities.forGame(gameKey, platform).normalizeRenderer(value)
}

private fun sanitizeAspectRatioValue(value: Int): Int {
    return if (value in 0..4) value else 1
}

private fun JSONObject.readUpscaleMultiplier(): Float {
    val doubleValue = optDouble("upscaleMultiplier", Double.NaN)
    return when {
        !doubleValue.isNaN() -> doubleValue.toFloat()
        has("upscaleMultiplier") -> optInt("upscaleMultiplier", UPSCALE_DEFAULT.toInt()).toFloat()
        else -> UPSCALE_DEFAULT
    }.let(::normalizeUpscale)
}

private fun decodeGamepadBindingsByPerGameJson(json: JSONObject?): Map<Int, Map<String, Int>> {
    if (json == null) return emptyMap()
    return runCatching {
        val result = mutableMapOf<Int, Map<String, Int>>()
        json.keys().forEach { key ->
            val padIndex = key.toIntOrNull() ?: return@forEach
            val bindingsObj = json.optJSONObject(key) ?: return@forEach
            val bindings = mutableMapOf<String, Int>()
            bindingsObj.keys().forEach { actionId ->
                val keyCode = bindingsObj.optInt(actionId, Int.MIN_VALUE)
                if (keyCode != Int.MIN_VALUE) bindings[actionId] = keyCode
            }
            if (bindings.isNotEmpty()) result[padIndex.coerceIn(0, 1)] = bindings
        }
        result
    }.getOrDefault(emptyMap())
}

private fun encodeGamepadBindingsPerGameJson(bindingsByPad: Map<Int, Map<String, Int>>): JSONObject {
    return JSONObject().apply {
        bindingsByPad.toSortedMap().forEach { (padIndex, bindings) ->
            if (bindings.isEmpty()) return@forEach
            put(
                padIndex.toString(),
                JSONObject().apply {
                    bindings.toSortedMap().forEach { (actionId, keyCode) ->
                        put(actionId, keyCode)
                    }
                }
            )
        }
    }
}
