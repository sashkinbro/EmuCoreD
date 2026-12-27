// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.platform.session

import android.content.Context
import android.view.Surface
import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.platform.CoreId
import java.io.File

/** Original identity never changes when SAF materializes an image into cache. */
data class EngineLaunchRequest(
    val context: Context,
    val platform: ConsolePlatform,
    val launchPath: String,
    val identityPath: String,
    val userDirectory: File,
    val options: Map<String, String> = emptyMap(),
    val startPaused: Boolean = false,
    val sourceDisplayName: String = File(launchPath).name
)

sealed interface EngineStartResult {
    data object Started : EngineStartResult
    data class Failed(val reason: String) : EngineStartResult
}

enum class EngineButton {
    A, B, X, Y, START, SELECT, L, R, L2, R2,
    UP, DOWN, LEFT, RIGHT, Z, C, HOME, PLUS, MINUS, ONE, TWO,
    /** The two sticks pressed in, and blowing into the microphone (Wii U GamePad). */
    L3, R3, MIC,
    /** Moving a Wii Remote or its Nunchuk, as buttons. New ones go last: the cores know a button by its place here. */
    SWING_UP, SWING_DOWN, SWING_LEFT, SWING_RIGHT, SWING_FORWARD, NUNCHUK_SHAKE,
    TILT_FORWARD, TILT_BACK, TILT_LEFT, TILT_RIGHT,
    /** The second D-pad of a Virtual Boy controller. */
    RIGHT_UP, RIGHT_DOWN, RIGHT_LEFT, RIGHT_RIGHT
}

/**
 * One adapter owns every worker, audio stream and native window it creates.
 * Blocking core work runs off the UI thread. State results acknowledge completed
 * I/O; accepting a queued native operation alone is not success.
 */
interface CoreSessionEngine {
    val coreId: CoreId
    val isRunning: Boolean
    val isPaused: Boolean
    suspend fun start(request: EngineLaunchRequest): EngineStartResult
    suspend fun pause()
    suspend fun resume()
    fun requestStop()
    suspend fun stop()
    fun attachSurface(surface: Surface?, width: Int, height: Int)
    /** The other screen of a console with two, in a window of its own that may come and go during play. */
    fun attachSecondarySurface(surface: Surface?, width: Int, height: Int) = Unit
    fun setButton(player: Int, button: EngineButton, pressed: Boolean)
    fun setAnalog(player: Int, x: Float, y: Float, secondary: Boolean = false): Boolean = false
    /** How far an analog L2/R2 is pulled, 0..1; the press itself still comes through [setButton], after this. */
    fun setTrigger(player: Int, right: Boolean, pull: Float) = Unit
    fun setTouch(x: Int, y: Int, pressed: Boolean): Boolean = false
    /** Why the guest ended by itself, as a code the app has a text for; null when the core gave no reason. */
    val failure: String? get() = null
    /** [listener] is told short codes of things worth showing the player during a game, on any thread. */
    fun setNoticeListener(listener: ((String) -> Unit)?) = Unit
    /** A touch on the secondary surface, in its pixels. */
    fun setSecondaryTouch(x: Float, y: Float, pressed: Boolean): Boolean = false
    fun setSpeed(multiplier: Float): Boolean
    /** While held, the game goes back, if its core can and the `rewind` option is on. */
    fun setRewinding(held: Boolean) = Unit
    suspend fun saveState(target: File): Boolean
    suspend fun loadState(source: File): Boolean
    suspend fun applyOption(key: String, value: String): Boolean
    suspend fun replaceCheats(codes: List<CoreCheatCode>): Boolean = codes.isEmpty()
    fun frameCount(): Long
    fun performanceSnapshot(nowMillis: Long): CorePerformanceSnapshot? = null
}
