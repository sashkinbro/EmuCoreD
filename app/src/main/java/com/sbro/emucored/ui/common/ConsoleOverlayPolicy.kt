// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common

import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.platform.CoreCapabilities
import com.sbro.emucored.core.platform.CoreOptionSchema
import com.sbro.emucored.data.CustomTouchControl
import com.sbro.emucored.data.PadKeys

/** Runtime projection only: a different console never rewrites a saved control layout. */
@kotlin.ConsistentCopyVisibility
data class ConsoleOverlayPolicy private constructor(
    val platform: ConsolePlatform,
    val wiiProfile: String
) {
    private val capabilities = CoreCapabilities.forPlatform(platform)
    /** A GameCube console, or a Wii game played with that console's controller. */
    val gameCubePad: Boolean = platform == ConsolePlatform.GAMECUBE ||
        (platform == ConsolePlatform.WII && wiiProfile == "gamecube")
    private val wiiRemote = platform == ConsolePlatform.WII && wiiProfile != "classic" && wiiProfile != "gamecube"
    /** A Wii U player who holds a Wii Remote. Its sticks tilt and point it, or the left one is the Nunchuk's. */
    private val wiiURemote = platform == ConsolePlatform.WIIU && wiiProfile in setOf("remote", "sideways", "nunchuk")
    val leftAnalog: Boolean = capabilities.supportsAnalogControls &&
        (platform != ConsolePlatform.WII || wiiProfile != "remote")
    // A Wii Remote uses the secondary analog input for its IR pointer.
    val rightAnalog: Boolean = capabilities.supportsAnalogControls
    /** The second D-pad of the controller, which takes the place and the keys of a right stick. */
    val rightDpad: Boolean = platform == ConsolePlatform.VB
    /** Buttons stand where other consoles have the right stick: these, or the C buttons of an N64. */
    val rightButtons: Boolean = rightDpad || platform == ConsolePlatform.N64
    val guestTouch: Boolean = platform in setOf(ConsolePlatform.NDS, ConsolePlatform.N3DS, ConsolePlatform.WIIU) ||
        wiiRemote

    fun inputAlias(id: String): String = when (id) {
        "up" -> "dpad_up"; "down" -> "dpad_down"; "left" -> "dpad_left"; "right" -> "dpad_right"
        "swap_screens" -> "swap_screen"
        "z" -> when {
            gameCubePad -> "select"
            platform == ConsolePlatform.N64 -> "zl"
            else -> "r"
        }
        "c" -> "l"; "plus" -> "start"; "minus" -> "select"; "one" -> "x"; "two" -> "y"
        else -> id
    }

    fun supportsAction(id: String): Boolean {
        if (id in setOf("z", "c", "one", "two", "plus", "minus")) {
            if (id == "z" && gameCubePad) return true
            if (id == "z" && platform == ConsolePlatform.N64) return true
            if (platform != ConsolePlatform.WII || gameCubePad) return false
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
        if (action in PadKeys.WII_MOVES) return wiiRemote && (action != "nunchuk_shake" || wiiProfile == "nunchuk")
        if (action !in BUTTON_ACTIONS) return false
        if (platform == ConsolePlatform.WIIU && wiiProfile != "gamepad") {
            if (action == "mic") return false
            if (wiiURemote && (action in setOf("l3", "r3", "zl") || wiiProfile != "nunchuk" && action in setOf("l", "r"))) return false
        }
        if (action in setOf("l3", "r3", "mic") && platform != ConsolePlatform.WIIU) return false
        if (gameCubePad && action in setOf("zl", "zr", "home")) return false
        if (platform == ConsolePlatform.WII) {
            if (action == "zl" && wiiProfile != "classic") return false
            if (action in setOf("l", "r") && wiiProfile == "remote") return false
        }
        return capabilities.supportsMappedAction(action)
    }

    fun supportsControl(id: String): Boolean = when (id) {
        "left_stick" -> leftAnalog
        "right_stick" -> rightAnalog || rightDpad
        "dpad_cluster" -> true
        "dpad_toggle" -> leftAnalog || rightAnalog
        else -> supportsAction(id)
    }

    /** ZR of a gamepad and of the touch layout, which a Wii Remote does not have, shakes it. */
    fun isShake(id: String): Boolean = (wiiRemote || wiiURemote) && id == "zr"

    /** Which way a move of the Wii Remote goes. */
    fun moveArrow(id: String): String = when (id.substringAfterLast('_')) {
        "up", "forward" -> "\u2191"; "down", "back" -> "\u2193"; "left" -> "\u2190"; "right" -> "\u2192"; else -> ""
    }

    /** Blows into the microphone: ZR on a DS, which has no such button, and an own button on a Wii U. */
    fun isBlow(id: String): Boolean = platform == ConsolePlatform.NDS && id == "zr" ||
        platform == ConsolePlatform.WIIU && id == "mic"

    /** A pad whose sticks can be pressed in; there a gamepad's own stick buttons do that. */
    val stickClicks: Boolean = platform == ConsolePlatform.WIIU && !wiiURemote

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
        gameCubePad && id == "select" -> "Z"
        isShake(id) -> "\u21C5"
        id == "nunchuk_shake" -> "N\u21C5"
        id == "swing_forward" -> "\u25CE"
        id.startsWith("swing_") -> when (moveArrow(id)) { "\u2191" -> "\u21D1"; "\u2193" -> "\u21D3"; "\u2190" -> "\u21D0"; else -> "\u21D2" }
        id.startsWith("tilt_") -> "T${moveArrow(id)}"
        isBlow(id) -> "MIC"
        // Held sideways 2 and 1 are where a gamepad has A and B.
        wiiURemote && id in setOf("a", "b", "x", "y") -> (if (wiiProfile == "sideways") "21AB" else "AB12")["abxy".indexOf(id)].toString()
        wiiURemote && id == "l" -> "C"
        wiiURemote && id == "r" -> "Z"
        platform == ConsolePlatform.WIIU && id == "start" -> "+"
        platform == ConsolePlatform.WIIU && id == "select" -> "\u2212"
        platform == ConsolePlatform.WIIU && id == "zl" -> "ZL"
        platform == ConsolePlatform.WIIU && id == "zr" -> "ZR"
        stickClicks && id == "l3" -> "L3"
        stickClicks && id == "r3" -> "R3"
        platform == ConsolePlatform.WIIU && id == "home" -> "\u2302"
        platform == ConsolePlatform.WII && !gameCubePad && id == "start" -> "+"
        platform == ConsolePlatform.WII && id == "select" -> "\u2212"
        platform == ConsolePlatform.WII && id == "home" -> "\u2302"
        wiiRemote && id == "x" -> "1"
        wiiRemote && id == "y" -> "2"
        platform == ConsolePlatform.WII && wiiProfile == "nunchuk" && id == "l" -> "C"
        platform == ConsolePlatform.WII && wiiProfile == "nunchuk" && id == "r" -> "Z"
        else -> null
    }

    /**
     * [buttonLabel] for mapping lists, where there is room to say which part of the controller an
     * input belongs to: the Nunchuk has no other name on the pad ("Left Stick Up" says little).
     */
    fun mappingLabel(id: String): String? {
        if (wiiRemote) {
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
        private val BUTTON_ACTIONS = setOf("a", "b", "x", "y", "l", "r", "zl", "zr", "start", "select", "home", "l3", "r3", "mic",
            "dpad_up", "dpad_down", "dpad_left", "dpad_right")
        /** The option that says which controller the first player holds: on a Wii and on a Wii U. */
        fun controllerOption(platform: ConsolePlatform): String =
            if (platform == ConsolePlatform.WIIU) "controller" else "wii_profile"

        /** [wiiProfile] is the value of [controllerOption]; without it the console's usual controller. */
        fun forPlatform(platform: ConsolePlatform, wiiProfile: String? = null): ConsoleOverlayPolicy =
            if (platform == ConsolePlatform.WIIU) ConsoleOverlayPolicy(platform,
                wiiProfile?.takeIf { it in setOf("pro", "remote", "sideways", "nunchuk") } ?: "gamepad")
            else ConsoleOverlayPolicy(platform, (if (wiiProfile == "sideways") "remote" else wiiProfile).takeIf { platform == ConsolePlatform.WII && it in setOf("remote", "nunchuk", "classic", "gamecube") }
                ?: "nunchuk")
    }
}
