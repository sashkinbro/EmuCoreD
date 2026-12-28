// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.data

import android.content.Context
import com.sbro.emucored.core.EmulatorStorage
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONObject
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json
import java.io.File

/**
 * What the game sees for each pad input, on top of every input device (touch overlay, gamepad,
 * keyboard). Keys are the emulator's pad key codes (see [PadKeys]), shared by every core; each
 * console offers only the buttons it has.
 */
@Serializable
data class InputRemapProfile(
    /** Swap A and B (confirm/cancel). */
    val swapConfirm: Boolean = false,
    /** L <-> ZL and R <-> ZR. */
    val swapShoulders: Boolean = false,
    /** Left stick <-> right stick (Circle Pad <-> C-Stick, control stick <-> C-stick). */
    val swapSticks: Boolean = false,
    /** D-pad drives the left stick (full tilt) instead of the D-pad. */
    val dpadAsLeftStick: Boolean = false,
    /** Left stick drives the D-pad (8 directions) instead of the stick. */
    val leftStickAsDpad: Boolean = false,
    /** Explicit per-button remaps, applied after the swaps: source key -> target key, [PadKeys.NONE] disables. */
    val buttonRemap: Map<Int, Int> = emptyMap(),
    /** Game buttons that auto-fire while held. */
    val turboKeys: Set<Int> = emptySet(),
    val turboRateHz: Int = DEFAULT_TURBO_RATE_HZ,
    /** Game buttons that latch: one press holds, the next releases. */
    val toggleKeys: Set<Int> = emptySet(),
    /** Left stick tilt while the walk modifier is held, in percent. */
    val walkPercent: Int = DEFAULT_WALK_PERCENT,
    /** Analog L2/R2 below this travel count as released. */
    val triggerDeadzonePercent: Int = 0,
    /** Analog L2/R2 past the dead zone report full press. */
    val digitalTriggers: Boolean = false
) {
    val isDefault: Boolean get() = this == InputRemapProfile()

    fun sanitized(): InputRemapProfile = copy(
        buttonRemap = buttonRemap.filter { (from, to) -> from in PadKeys.REMAPPABLE && (to in PadKeys.REMAPPABLE || to == PadKeys.NONE) && from != to },
        turboKeys = turboKeys.filterTo(LinkedHashSet()) { it in PadKeys.TURBO_CAPABLE },
        toggleKeys = toggleKeys.filterTo(LinkedHashSet()) { it in PadKeys.TURBO_CAPABLE },
        turboRateHz = turboRateHz.coerceIn(MIN_TURBO_RATE_HZ, MAX_TURBO_RATE_HZ),
        walkPercent = walkPercent.coerceIn(MIN_WALK_PERCENT, 100),
        triggerDeadzonePercent = triggerDeadzonePercent.coerceIn(0, MAX_TRIGGER_DEADZONE_PERCENT)
    )

    companion object {
        const val DEFAULT_TURBO_RATE_HZ = 12
        const val MIN_TURBO_RATE_HZ = 4
        const val MAX_TURBO_RATE_HZ = 30
        const val DEFAULT_WALK_PERCENT = 50
        const val MIN_WALK_PERCENT = 10
        const val MAX_TRIGGER_DEADZONE_PERCENT = 80
    }
}

/**
 * Pad key codes shared by every EmuCoreD core (the input layer translates them per console), plus
 * app-side virtual keys. Face buttons are named after the Nintendo letter in each position:
 * [B] bottom, [A] right, [Y] left, [X] top.
 */
object PadKeys {
    const val NONE = -1
    const val UP = 19
    const val DOWN = 20
    const val LEFT = 21
    const val RIGHT = 22
    const val B = 96
    const val A = 97
    const val Y = 99
    const val X = 100
    const val L = 102
    const val R = 103
    const val ZL = 104
    const val ZR = 105
    const val HOME = 106
    const val START = 108
    const val SELECT = 109
    const val LEFT_STICK_UP = 110
    const val LEFT_STICK_RIGHT = 111
    const val LEFT_STICK_DOWN = 112
    const val LEFT_STICK_LEFT = 113
    const val RIGHT_STICK_UP = 120
    const val RIGHT_STICK_RIGHT = 121
    const val RIGHT_STICK_DOWN = 122
    const val RIGHT_STICK_LEFT = 123

    /** The analog triggers (gamepad L2/R2 axes land here); their travel is shaped by the trigger dead zone. */
    const val L2 = ZL
    const val R2 = ZR

    /** Virtual: while held, the left stick tilt is scaled to [InputRemapProfile.walkPercent]. Never reaches the core. */
    const val WALK = 131

    /** Wii U GamePad: the sticks pressed in and the microphone. */
    const val L3 = 128
    const val R3 = 129
    const val MIC = 130

    /** Moving a Wii Remote or its Nunchuk; the key of an action is the first one plus its place here. */
    val WII_MOVES = listOf("swing_up", "swing_down", "swing_left", "swing_right", "swing_forward",
        "nunchuk_shake", "tilt_forward", "tilt_back", "tilt_left", "tilt_right")
    fun wiiMove(actionId: String): Int? = WII_MOVES.indexOf(actionId).takeIf { it >= 0 }?.plus(132)

    val DPAD = listOf(UP, RIGHT, DOWN, LEFT)
    val LEFT_STICK = listOf(LEFT_STICK_UP, LEFT_STICK_RIGHT, LEFT_STICK_DOWN, LEFT_STICK_LEFT)
    val RIGHT_STICK = listOf(RIGHT_STICK_UP, RIGHT_STICK_RIGHT, RIGHT_STICK_DOWN, RIGHT_STICK_LEFT)
    val STICK_DIRECTIONS: Set<Int> = (LEFT_STICK + RIGHT_STICK).toSet()

    /** Every button the remap table can offer, in pad order; each console shows its own subset. */
    val BUTTONS = listOf(A, B, X, Y, L, R, ZL, ZR, START, SELECT, HOME, L3, R3, MIC, UP, DOWN, LEFT, RIGHT)
    val REMAPPABLE: Set<Int> = (BUTTONS + LEFT_STICK + RIGHT_STICK).toSet()
    val TURBO_CAPABLE: Set<Int> = setOf(A, B, X, Y, L, R, ZL, ZR, UP, DOWN, LEFT, RIGHT)

    /** The overlay / gamepad action id of a key, as [com.sbro.emucored.ui.common.ConsoleOverlayPolicy] names it. */
    fun actionId(key: Int): String? = when (key) {
        A -> "a"
        B -> "b"
        X -> "x"
        Y -> "y"
        L -> "l"
        R -> "r"
        ZL -> "zl"
        ZR -> "zr"
        HOME -> "home"
        L3 -> "l3"
        R3 -> "r3"
        MIC -> "mic"
        START -> "start"
        SELECT -> "select"
        UP -> "dpad_up"
        DOWN -> "dpad_down"
        LEFT -> "dpad_left"
        RIGHT -> "dpad_right"
        LEFT_STICK_UP -> "left_stick_up"
        LEFT_STICK_RIGHT -> "left_stick_right"
        LEFT_STICK_DOWN -> "left_stick_down"
        LEFT_STICK_LEFT -> "left_stick_left"
        RIGHT_STICK_UP -> "right_stick_up"
        RIGHT_STICK_RIGHT -> "right_stick_right"
        RIGHT_STICK_DOWN -> "right_stick_down"
        RIGHT_STICK_LEFT -> "right_stick_left"
        else -> null
    }

    /** Buttons a console really has, in pad order. */
    fun buttonsFor(platform: com.sbro.emucored.core.platform.ConsolePlatform): List<Int> {
        val policy = com.sbro.emucored.ui.common.ConsoleOverlayPolicy.forPlatform(platform)
        return BUTTONS.filter { key -> actionId(key)?.let(policy::supportsAction) == true }
    }

    fun hasLeftStick(platform: com.sbro.emucored.core.platform.ConsolePlatform): Boolean =
        com.sbro.emucored.ui.common.ConsoleOverlayPolicy.forPlatform(platform).leftAnalog

    fun hasRightStick(platform: com.sbro.emucored.core.platform.ConsolePlatform): Boolean =
        com.sbro.emucored.ui.common.ConsoleOverlayPolicy.forPlatform(platform).supportsControl("right_stick")

    /** Stick directions a console has (empty for the handhelds and 8/16-bit consoles); on a Virtual Boy the second D-pad. */
    fun sticksFor(platform: com.sbro.emucored.core.platform.ConsolePlatform): List<Int> =
        (if (hasLeftStick(platform)) LEFT_STICK else emptyList()) +
            (if (hasRightStick(platform)) RIGHT_STICK else emptyList())

    /** The symbol printed on the console's own button (Z on a GameCube, C buttons on an N64, + and − on a Wii). */
    fun label(key: Int, platform: com.sbro.emucored.core.platform.ConsolePlatform? = null): String {
        val consoleLabel = platform?.let { console ->
            actionId(key)?.let { com.sbro.emucored.ui.common.ConsoleOverlayPolicy.forPlatform(console).buttonLabel(it) }
        }
        if (consoleLabel != null) return consoleLabel
        val n64 = platform == com.sbro.emucored.core.platform.ConsolePlatform.N64
        return when (key) {
            A -> "A"
            B -> "B"
            X -> "X"
            Y -> "Y"
            L -> "L"
            R -> "R"
            ZL -> "ZL"
            ZR -> "ZR"
            HOME -> "Home"
            L3 -> "L3"
            R3 -> "R3"
            MIC -> "MIC"
            START -> "Start"
            SELECT -> "Select"
            UP -> "↑"
            DOWN -> "↓"
            LEFT -> "←"
            RIGHT -> "→"
            LEFT_STICK_UP -> "L↑"
            LEFT_STICK_DOWN -> "L↓"
            LEFT_STICK_LEFT -> "L←"
            LEFT_STICK_RIGHT -> "L→"
            RIGHT_STICK_UP -> if (n64) "C↑" else "R↑"
            RIGHT_STICK_DOWN -> if (n64) "C↓" else "R↓"
            RIGHT_STICK_LEFT -> if (n64) "C←" else "R←"
            RIGHT_STICK_RIGHT -> if (n64) "C→" else "R→"
            else -> "—"
        }
    }
}

/** A game's own on-screen stick feel and idle dimming (Game manager → Controls). */
@Serializable
data class ControlFeelOverride(
    val floatingLeft: Boolean = false,
    val floatingRight: Boolean = false,
    val deadzonePercent: Int = AppPreferences.DEFAULT_TOUCH_STICK_DEADZONE,
    val response: Int = AppPreferences.TOUCH_STICK_RESPONSE_LINEAR,
    val snap8: Boolean = false,
    val autoDimSeconds: Int = AppPreferences.DEFAULT_OVERLAY_AUTO_DIM_SECONDS,
    val dimOpacity: Int = AppPreferences.DEFAULT_OVERLAY_DIM_OPACITY
) {
    fun sanitized() = copy(
        deadzonePercent = deadzonePercent.coerceIn(0, AppPreferences.MAX_TOUCH_STICK_DEADZONE),
        response = response.coerceIn(AppPreferences.TOUCH_STICK_RESPONSE_LINEAR, AppPreferences.TOUCH_STICK_RESPONSE_FAST),
        autoDimSeconds = autoDimSeconds.coerceIn(0, AppPreferences.MAX_OVERLAY_AUTO_DIM_SECONDS),
        dimOpacity = dimOpacity.coerceIn(AppPreferences.MIN_OVERLAY_DIM_OPACITY, 90)
    )
}

/** The global remap profile plus per-console and per-game overrides, stored in one small JSON file. */
@Serializable
data class InputRemapStore(
    val global: InputRemapProfile = InputRemapProfile(),
    /** Per-console profiles keyed by [com.sbro.emucored.core.platform.ConsolePlatform.id]; absent = [global]. */
    val consoles: Map<String, InputRemapProfile> = emptyMap(),
    /** Per-game profiles keyed by the per-game settings key; absent = the game follows [global]. */
    val games: Map<String, InputRemapProfile> = emptyMap(),
    /** Per-game on-screen stick feel / idle dimming; absent = the game follows the app settings. */
    val feel: Map<String, ControlFeelOverride> = emptyMap()
) {
    fun forGame(gameKey: String?, consoleId: String? = null): InputRemapProfile =
        gameKey?.let(games::get) ?: forConsole(consoleId)

    /**
     * What the pad does in a running game. A console without a stick has nothing for a gamepad's stick
     * to move, so there it drives the D-pad, and the D-pad never turns into a stick.
     */
    fun inGame(gameKey: String?, consoleId: String?): InputRemapProfile {
        val profile = forGame(gameKey, consoleId)
        val console = com.sbro.emucored.core.platform.ConsolePlatform.fromId(consoleId) ?: return profile
        if (com.sbro.emucored.core.platform.CoreCapabilities.forPlatform(console).supportsAnalogControls) return profile
        return profile.copy(leftStickAsDpad = true, dpadAsLeftStick = false, swapSticks = false)
    }

    /** What Settings → Controls edits for one console: its own profile, else the global one. */
    fun forConsole(consoleId: String?): InputRemapProfile = consoleId?.let(consoles::get) ?: global
}

class InputRemapRepository(context: Context) {
    private val file = File(EmulatorStorage.appStateDir(context.applicationContext), FILE_NAME)

    fun read(): InputRemapStore = runCatching {
        if (!file.isFile) return InputRemapStore()
        JSON.decodeFromString(InputRemapStore.serializer(), file.readText()).sanitizedStore()
    }.getOrDefault(InputRemapStore())

    /** The whole store (global and per-game remaps, per-game stick feel) for settings backups. */
    fun exportJson(): JSONObject = JSONObject(JSON.encodeToString(InputRemapStore.serializer(), read()))

    /** Replaces the store with one from a backup; invalid entries are dropped, not trusted. */
    suspend fun importJson(json: JSONObject) {
        val incoming = JSON.decodeFromString(InputRemapStore.serializer(), json.toString()).sanitizedStore()
        update { incoming }
    }

    private fun InputRemapStore.sanitizedStore(): InputRemapStore = copy(
        global = global.sanitized(),
        consoles = consoles.mapValues { it.value.sanitized() }
            .filterKeys { com.sbro.emucored.core.platform.ConsolePlatform.fromId(it) != null },
        games = games.mapValues { it.value.sanitized() }.filterKeys { it.isNotBlank() }.entries
            .take(MAX_GAME_PROFILES).associate { it.key to it.value },
        feel = feel.mapValues { it.value.sanitized() }.filterKeys { it.isNotBlank() }.entries
            .take(MAX_GAME_PROFILES).associate { it.key to it.value }
    )

    suspend fun update(transform: (InputRemapStore) -> InputRemapStore): InputRemapStore = withContext(Dispatchers.IO) {
        LOCK.withLock {
            val next = transform(read())
            file.parentFile?.mkdirs()
            file.replaceAtomically { it.write(JSON.encodeToString(InputRemapStore.serializer(), next).toByteArray(Charsets.UTF_8)) }
            com.sbro.emucored.core.InputRemapper.setProfile(next.inGame(activeGameKey, activeConsoleId))
            mutableActiveFeel.value = activeGameKey?.let(next.feel::get)
            next
        }
    }

    /** Call when a game starts (its per-game key) or stops (null); applies the matching profile. */
    suspend fun activateGame(gameKey: String?, consoleId: String? = null) = withContext(Dispatchers.IO) {
        activeGameKey = gameKey
        activeConsoleId = consoleId
        val store = read()
        com.sbro.emucored.core.InputRemapper.setProfile(store.inGame(gameKey, consoleId))
        mutableActiveFeel.value = gameKey?.let(store.feel::get)
    }

    /** null removes the game's own stick feel so it follows the app settings again. */
    suspend fun setGameFeel(gameKey: String, feel: ControlFeelOverride?) = update { store ->
        store.copy(feel = if (feel == null) store.feel - gameKey else store.feel + (gameKey to feel.sanitized()))
    }

    suspend fun setGlobal(profile: InputRemapProfile) = update { it.copy(global = profile.sanitized()) }

    /** One console's own profile (Settings → Controls with that console selected). */
    suspend fun setConsole(consoleId: String, profile: InputRemapProfile) = update { store ->
        store.copy(consoles = store.consoles + (consoleId to profile.sanitized()))
    }

    /** null removes the game's own profile so it follows the global one again. */
    suspend fun setGame(gameKey: String, profile: InputRemapProfile?) = update { store ->
        store.copy(games = if (profile == null) store.games - gameKey else store.games + (gameKey to profile.sanitized()))
    }

    companion object {
        private const val FILE_NAME = "input-remap.json"
        private const val MAX_GAME_PROFILES = 2000
        private val LOCK = Mutex()
        @Volatile
        private var activeGameKey: String? = null
        @Volatile
        private var activeConsoleId: String? = null
        private val mutableActiveFeel = kotlinx.coroutines.flow.MutableStateFlow<ControlFeelOverride?>(null)
        /** The running game's own stick feel, or null when it follows the app settings. */
        val activeFeel: kotlinx.coroutines.flow.StateFlow<ControlFeelOverride?> = mutableActiveFeel
        private val JSON = Json { ignoreUnknownKeys = true; encodeDefaults = false }
    }
}
