// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.platform

/** Implemented frontend features, not a promise of everything an upstream engine can do. */
class CoreCapabilities private constructor(
    val rendererIds: List<Int>,
    val defaultRenderer: Int?,
    val supportsN3dsOptions: Boolean,
    val supportsAnalogControls: Boolean,
    val screenCount: Int,
    private val internalScaleLimits: Map<Int, Int>,
    private val mappedActions: Set<String> = dsActions,
    val supportsSaveStates: Boolean = true
) {
    val supportsScreenSwap: Boolean get() = screenCount == 2

    fun maxInternalScale(rendererId: Int): Int = internalScaleLimits[rendererId] ?: 1

    fun supportsMappedAction(action: String): Boolean = when {
        supportsN3dsOptions -> true
        else -> action in mappedActions
    }

    companion object {
        /** Every console with an internal resolution offers the same steps. */
        const val MAX_SCALE = 10

        private val dsActions = setOf("a", "b", "x", "y", "l", "r", "zr", "start", "select",
            "dpad_up", "dpad_down", "dpad_left", "dpad_right", "quick_save", "quick_load",
            "swap_screens", "toggle_second_screen")
        private val n3ds = CoreCapabilities(listOf(12, 14), 14, true, true, 2, mapOf(12 to MAX_SCALE, 14 to MAX_SCALE))
        private val nds = CoreCapabilities(listOf(13, 14), 13, false, false, 2, mapOf(14 to MAX_SCALE, 13 to 1))
        private val basicActions = setOf("a", "b", "start", "select", "dpad_up", "dpad_down", "dpad_left", "dpad_right", "quick_save", "quick_load")
        private val analogActions = setOf("left_stick_up", "left_stick_down", "left_stick_left", "left_stick_right",
            "right_stick_up", "right_stick_down", "right_stick_left", "right_stick_right")
        private val gameCube = CoreCapabilities(listOf(14, 12), 14, false, true, 1, mapOf(14 to MAX_SCALE, 12 to MAX_SCALE),
            basicActions + analogActions + setOf("x", "y", "l", "r", "zl", "zr", "z"))
        private val wii = CoreCapabilities(listOf(14, 12), 14, false, true, 1, mapOf(14 to MAX_SCALE, 12 to MAX_SCALE),
            basicActions + analogActions + setOf("x", "y", "l", "r", "zl", "zr", "z", "home", "plus", "minus", "one", "two"))
        // Vulkan only; the resolution comes from the core's own option.
        private val wiiU = CoreCapabilities(listOf(14), 14, false, true, 2, mapOf(14 to MAX_SCALE),
            basicActions + analogActions + setOf("x", "y", "l", "r", "zl", "zr", "home", "l3", "r3", "mic", "swap_screens", "toggle_second_screen"))
        private val gba = CoreCapabilities(listOf(13), 13, false, false, 1, emptyMap(), basicActions + setOf("l", "r"))
        private val gameBoy = CoreCapabilities(listOf(13), 13, false, false, 1, emptyMap(), basicActions)
        private val snes = CoreCapabilities(listOf(13), 13, false, false, 1, emptyMap(), basicActions + setOf("x", "y", "l", "r"))
        // The right stick stands for the second D-pad of its controller.
        private val virtualBoy = CoreCapabilities(listOf(13), 13, false, false, 1, emptyMap(), basicActions +
            setOf("l", "r", "right_stick_up", "right_stick_down", "right_stick_left", "right_stick_right"))
        private val n64 = CoreCapabilities(listOf(12), 12, false, true, 1, mapOf(12 to MAX_SCALE),
            // Its Select slot is the C-left button, which has no other place on a gamepad.
            basicActions + analogActions + setOf("x", "y", "l", "r", "zl", "zr", "z"))

        fun forPlatform(platform: ConsolePlatform): CoreCapabilities = when (platform) {
            ConsolePlatform.N3DS -> n3ds
            ConsolePlatform.NDS -> nds
            ConsolePlatform.N64 -> n64
            ConsolePlatform.GAMECUBE -> gameCube
            ConsolePlatform.WII -> wii
            ConsolePlatform.WIIU -> wiiU
            ConsolePlatform.GBA -> gba
            ConsolePlatform.GB, ConsolePlatform.GBC, ConsolePlatform.NES -> gameBoy
            ConsolePlatform.SNES -> snes
            ConsolePlatform.VB -> virtualBoy
        }
    }
}
