package com.sbro.emucored.ui.common

import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.platform.CoreCapabilities
import com.sbro.emucored.core.platform.CoreOptionSchema
import com.sbro.emucored.data.CustomTouchControl

/** Runtime projection only: a different console never rewrites a saved control layout. */
@kotlin.ConsistentCopyVisibility
data class ConsoleOverlayPolicy private constructor(
    val platform: ConsolePlatform,
    val wiiProfile: String
) {
    private val capabilities = CoreCapabilities.forPlatform(platform)
    val leftAnalog: Boolean = capabilities.supportsAnalogControls &&
        (platform != ConsolePlatform.WII || wiiProfile != "remote")
    // A Wii Remote uses the secondary analog input for its IR pointer.
    val rightAnalog: Boolean = capabilities.supportsAnalogControls
    val guestTouch: Boolean = platform in setOf(ConsolePlatform.NDS, ConsolePlatform.N3DS) ||
        (platform == ConsolePlatform.WII && wiiProfile != "classic")

    fun inputAlias(id: String): String = when (id) {
        "up" -> "dpad_up"; "down" -> "dpad_down"; "left" -> "dpad_left"; "right" -> "dpad_right"
        "swap_screens" -> "swap_screen"
        "z" -> when (platform) {
            ConsolePlatform.GAMECUBE -> "select"
            ConsolePlatform.N64 -> "zl"
            else -> "r"
        }
        "c" -> "l"; "plus" -> "start"; "minus" -> "select"; "one" -> "x"; "two" -> "y"
        else -> id
    }

    fun supportsAction(id: String): Boolean {
        if (id in setOf("z", "c", "one", "two", "plus", "minus")) {
            if (id == "z" && platform == ConsolePlatform.GAMECUBE) return true
            if (id == "z" && platform == ConsolePlatform.N64) return true
            if (platform != ConsolePlatform.WII) return false
            if (id in setOf("c", "z") && wiiProfile != "nunchuk") return false
            if (id in setOf("one", "two") && wiiProfile == "classic") return false
        }
        val action = inputAlias(id)
        if (action == "swap_screen") return capabilities.supportsScreenSwap
        if (action == "fast_forward") return true
        if (action == "rewind") return CoreOptionSchema.options(platform).any { it.key == "rewind" }
        if (action == "touch") return platform == ConsolePlatform.N3DS
        // Walk scales the left stick, so it exists only where there is one.
        if (action == "walk") return leftAnalog
        if (action == "left_input_toggle") return leftAnalog || rightAnalog
        if (action !in BUTTON_ACTIONS) return false
        if (platform == ConsolePlatform.GAMECUBE && action in setOf("zl", "zr")) return false
        if (platform == ConsolePlatform.WII) {
            if (action == "zl" && wiiProfile != "classic") return false
            if (action in setOf("l", "r") && wiiProfile == "remote") return false
        }
        return capabilities.supportsMappedAction(action)
    }

    fun supportsControl(id: String): Boolean = when (id) {
        "left_stick" -> leftAnalog
        "right_stick" -> rightAnalog
        "dpad_cluster" -> true
        "dpad_toggle" -> leftAnalog || rightAnalog
        else -> supportsAction(id)
    }

    /** ZR of a gamepad and of the touch layout, which a Wii Remote does not have, shakes it. */
    fun isShake(id: String): Boolean = platform == ConsolePlatform.WII && wiiProfile != "classic" && id == "zr"

    /** ZR, which a DS does not have, blows into its microphone. */
    fun isBlow(id: String): Boolean = platform == ConsolePlatform.NDS && id == "zr"

    /** Symbols printed on the console's physical buttons are language independent. */
    fun buttonLabel(id: String): String? = when {
        platform == ConsolePlatform.N64 && id == "zl" -> "Z"
        platform == ConsolePlatform.N64 && id == "right_stick" -> "C"
        platform == ConsolePlatform.N64 && id == "x" -> "C↑"
        platform == ConsolePlatform.N64 && id == "y" -> "C↓"
        platform == ConsolePlatform.N64 && id == "zr" -> "C→"
        platform == ConsolePlatform.N64 && id == "select" -> "C←"
        platform == ConsolePlatform.N64 && id == "right_stick_up" -> "C↑"
        platform == ConsolePlatform.N64 && id == "right_stick_down" -> "C↓"
        platform == ConsolePlatform.N64 && id == "right_stick_left" -> "C←"
        platform == ConsolePlatform.N64 && id == "right_stick_right" -> "C→"
        platform == ConsolePlatform.GAMECUBE && id == "select" -> "Z"
        isShake(id) -> "\u21C5"
        isBlow(id) -> "MIC"
        platform == ConsolePlatform.WII && id == "start" -> "+"
        platform == ConsolePlatform.WII && id == "select" -> "\u2212"
        platform == ConsolePlatform.WII && id == "home" -> "\u2302"
        platform == ConsolePlatform.WII && wiiProfile != "classic" && id == "x" -> "1"
        platform == ConsolePlatform.WII && wiiProfile != "classic" && id == "y" -> "2"
        platform == ConsolePlatform.WII && wiiProfile == "nunchuk" && id == "l" -> "C"
        platform == ConsolePlatform.WII && wiiProfile == "nunchuk" && id == "r" -> "Z"
        else -> null
    }

    /**
     * [buttonLabel] for mapping lists, where there is room to say which part of the controller an
     * input belongs to: the Nunchuk has no other name on the pad ("Left Stick Up" says little).
     */
    fun mappingLabel(id: String): String? {
        if (platform == ConsolePlatform.WII && wiiProfile != "classic") {
            val arrow = when (id.substringAfterLast('_')) {
                "up" -> "\u2191"; "down" -> "\u2193"; "left" -> "\u2190"; "right" -> "\u2192"; else -> ""
            }
            if (id.startsWith("right_stick_")) return "Wii Remote IR $arrow"
            if (wiiProfile == "nunchuk") {
                if (id.startsWith("left_stick_")) return "Nunchuk $arrow"
                if (id == "l" || id == "r") return "Nunchuk ${buttonLabel(id)}"
            }
        }
        return buttonLabel(id)
    }

    fun customControls(controls: List<CustomTouchControl>): List<CustomTouchControl> = controls
        .filter { supportsAction(it.actionId) }
        .map { control ->
            if (control.secondaryActionId == null || supportsAction(control.secondaryActionId)) control
            else control.copy(secondaryActionId = null)
        }

    companion object {
        private val BUTTON_ACTIONS = setOf("a", "b", "x", "y", "l", "r", "zl", "zr", "start", "select", "home",
            "dpad_up", "dpad_down", "dpad_left", "dpad_right")
        fun forPlatform(platform: ConsolePlatform, wiiProfile: String = "nunchuk"): ConsoleOverlayPolicy =
            ConsoleOverlayPolicy(platform, (if (wiiProfile == "sideways") "remote" else wiiProfile).takeIf { platform == ConsolePlatform.WII && it in setOf("remote", "nunchuk", "classic") }
                ?: "nunchuk")
    }
}
