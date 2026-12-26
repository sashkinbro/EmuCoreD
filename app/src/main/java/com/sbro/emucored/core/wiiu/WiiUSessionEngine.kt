// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import android.util.Log
import android.view.Surface
import com.sbro.emucored.core.GpuDriverManager
import com.sbro.emucored.core.GpuDriverPreferences
import com.sbro.emucored.core.GpuDriverSupport
import com.sbro.emucored.core.SoftwareKeyboard
import com.sbro.emucored.core.platform.CoreId
import com.sbro.emucored.core.platform.session.CoreCheatCode
import com.sbro.emucored.core.platform.session.CorePerformanceSampler
import com.sbro.emucored.core.platform.session.CorePerformanceSnapshot
import com.sbro.emucored.core.platform.session.CoreSessionEngine
import com.sbro.emucored.core.platform.session.EngineButton
import com.sbro.emucored.core.platform.session.EngineLaunchRequest
import com.sbro.emucored.core.platform.session.EngineStartResult
import com.sbro.emucored.core.platform.session.GuestRumble
import java.io.File
import java.util.concurrent.Executors
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext

/**
 * The Wii U core, which runs in a process of its own (see coreWiiU/README.md). A file that Android's chooser gave us
 * is passed on as its content address: the core opens it itself.
 */
class WiiUSessionEngine(override val coreId: CoreId) : CoreSessionEngine {
    private val lifecycle = Mutex()
    @Volatile private var session: WiiUSession? = null
    @Volatile private var stretch = false
    private val surfaces = Any()
    private var tv = Attached()
    private var gamePad = Attached()
    private class Attached(val surface: Surface? = null, val width: Int = 0, val height: Int = 0)

    override val isRunning: Boolean get() = session?.isRunning == true
    override val isPaused: Boolean get() = session?.isPaused == true
    /** Why the last game ended if it was not asked to, for example [WiiUErrors.PROCESS_DIED]. */
    override val failure: String? get() = session?.failure ?: lastFailure
    /** The core's own words on it, in English. */
    val failureDetail: String? get() = session?.lastCoreMessage ?: lastDetail
    @Volatile private var lastFailure: String? = null
    @Volatile private var lastDetail: String? = null
    @Volatile private var notice: ((String) -> Unit)? = null
    override fun setNoticeListener(listener: ((String) -> Unit)?) { notice = listener }

    private val keyboardWorker = Executors.newSingleThreadExecutor { Thread(it, "WiiU-Keyboard").apply { isDaemon = true } }
    private val listener = object : WiiUSession.Listener {
        override fun onRumble(player: Int, strength: Float) = GuestRumble.shared.set(player, strength)
        override fun onKeyboard(text: String, maxLength: Int) {
            keyboardWorker.execute {
                val typed = SoftwareKeyboard.execute(SoftwareKeyboard.KeyboardConfig().apply {
                    buttonConfig = SoftwareKeyboard.BUTTON_DUAL
                    maxTextLength = maxLength
                    initialText = text
                    rules = SoftwareKeyboard.AnyText
                })
                // a dismissed dialog is the console keyboard's Cancel
                if (typed.button == SoftwareKeyboard.BUTTON_DUAL) session?.sendKeyboardText(typed.text, done = true)
                else session?.cancelKeyboard()
            }
        }
        override fun onKeyboardClosed() = SoftwareKeyboard.cancelPending()
        override fun onDriverFallback() { notice?.invoke("wiiu_driver_fallback"); Unit }
        override fun onCheatsNotForThisVersion(count: Int) { notice?.invoke("wiiu_cheats_other_version"); Unit }
        override fun onEnded(failure: String?) = quiet()
    }
    private fun quiet() {
        for (player in 0..3) GuestRumble.shared.set(player, 0f)
        SoftwareKeyboard.cancelPending()
    }

    override suspend fun start(request: EngineLaunchRequest): EngineStartResult {
        try {
            return withContext(Dispatchers.IO) { lifecycle.withLock { startLocked(request) } }
        } catch (cancelled: CancellationException) {
            stop()
            throw cancelled
        }
    }

    private fun startLocked(request: EngineLaunchRequest): EngineStartResult {
        if (request.platform.core != coreId) return EngineStartResult.Failed("wiiu_platform_unsupported")
        if (session != null) return EngineStartResult.Failed(WiiUErrors.SESSION_BUSY)
        lastFailure = null
        lastDetail = null
        resetPerformance()
        resetPads()
        stretch = request.options["aspect_ratio"] == "stretch"
        val next = WiiUSession(WiiUAndroidHost(request.context), listener)
        synchronized(surfaces) {
            session = next
            next.attachTv(tv.surface, tv.width, tv.height)
            next.attachGamePad(gamePad.surface, gamePad.width, gamePad.height)
        }
        cheatFolder = File(request.userDirectory, "cheats").also { it.deleteRecursively() } // of the last game
        val error = next.start(WiiULaunch(request.launchPath, request.userDirectory.absolutePath,
            options = request.options + (WiiUOptions.CUSTOM_DRIVER_PATH to driverFolder(request)), paused = request.startPaused))
        if (error == null) return EngineStartResult.Started
        lastDetail = next.lastCoreMessage
        lastFailure = error
        session = null
        return EngineStartResult.Failed(error)
    }

    /** The folder of the driver chosen for this game or console, empty for the device's own. */
    private fun driverFolder(request: EngineLaunchRequest): String {
        request.options[WiiUOptions.CUSTOM_DRIVER_PATH]?.let { return it }
        if (!GpuDriverSupport.deviceSupported()) return ""
        val manager = GpuDriverManager(request.context)
        return GpuDriverPreferences(request.context).effective(request.platform, request.identityPath)
            ?.let(manager::readMainLibraryPath)?.let(manager::resolveUsableDriverPath)?.let { File(it).parent }.orEmpty()
    }

    override suspend fun pause() = setPaused(true)
    override suspend fun resume() = setPaused(false)
    private suspend fun setPaused(paused: Boolean) {
        resetPerformance()
        withContext(Dispatchers.IO) { session?.setPaused(paused) }
    }

    override fun requestStop() { session?.requestStop() }
    override suspend fun stop() {
        val ending = session ?: return
        withContext(NonCancellable + Dispatchers.IO) {
            ending.requestStop() // also ends a start that holds the lock
            lifecycle.withLock {
                ending.stop()
                if (session === ending) {
                    lastFailure = ending.failure
                    lastDetail = ending.lastCoreMessage
                    session = null
                }
                quiet()
                resetPerformance()
            }
        }
    }

    // ---- Screens ----
    /** The main surface shows the TV, or the GamePad when the option "main_screen" says so. */
    override fun attachSurface(surface: Surface?, width: Int, height: Int) = synchronized(surfaces) {
        tv = Attached(surface, width.coerceAtLeast(0), height.coerceAtLeast(0))
        session?.attachTv(surface, tv.width, tv.height)
        Unit
    }
    /** A second surface, beside the first or on another display, shows the other screen. It may come and go during play. */
    override fun attachSecondarySurface(surface: Surface?, width: Int, height: Int) = synchronized(surfaces) {
        gamePad = Attached(surface, width.coerceAtLeast(0), height.coerceAtLeast(0))
        session?.attachGamePad(surface, gamePad.width, gamePad.height)
        Unit
    }

    /** A touch on the main surface; lands on the GamePad where it would be if its picture were shown there. */
    override fun setTouch(x: Int, y: Int, pressed: Boolean): Boolean = touch(tv, x.toFloat(), y.toFloat(), pressed)
    /** A touch on the GamePad surface, in its pixels. */
    override fun setSecondaryTouch(x: Float, y: Float, pressed: Boolean): Boolean = touch(gamePad, x, y, pressed)
    private fun touch(on: Attached, x: Float, y: Float, pressed: Boolean): Boolean {
        val target = session?.takeIf(WiiUSession::isRunning) ?: return false
        if (!pressed) { target.sendTouch(0f, 0f, false); return true }
        val (touchX, touchY) = WiiUTouchArea.toGamePad(x, y, on.width, on.height, stretch) ?: return false
        target.sendTouch(touchX, touchY, true)
        return true
    }

    // ---- Buttons and sticks ----
    private class Pad {
        val held = HashSet<EngineButton>()
        val axes = FloatArray(4)
    }
    private val pads = Array(PLAYERS) { Pad() }
    private fun resetPads() = pads.forEach { synchronized(it) { it.held.clear(); it.axes.fill(0f) } }
    private inline fun change(player: Int, action: Pad.() -> Unit): Boolean {
        val pad = pads.getOrNull(player) ?: return false
        synchronized(pad) {
            pad.action()
            val (lx, ly, rx, ry) = pad.axes
            session?.sendPad(player, pad.held.fold(0) { bits, button -> bits or wiiUButton(button) }, lx, ly, rx, ry)
        }
        return true
    }
    override fun setButton(player: Int, button: EngineButton, pressed: Boolean) {
        change(player) { if (pressed) held += button else held -= button }
    }
    override fun setAnalog(player: Int, x: Float, y: Float, secondary: Boolean): Boolean {
        if (!x.isFinite() || !y.isFinite()) return false
        return change(player) {
            val first = if (secondary) 2 else 0
            axes[first] = x.coerceIn(-1f, 1f)
            axes[first + 1] = y.coerceIn(-1f, 1f)
        }
    }

    // ---- The rest ----
    /** The console's clock runs at 0.5, 1, 2 or 4 times its speed. */
    override fun setSpeed(multiplier: Float): Boolean = session?.setSpeed(multiplier) == true
    override suspend fun saveState(target: File): Boolean = quickState(target, false)
    override suspend fun loadState(source: File): Boolean = quickState(source, true)
    private suspend fun quickState(file: File, load: Boolean): Boolean = withContext(Dispatchers.IO) {
        val current = session ?: return@withContext false
        val error = current.quickState(file.absolutePath, load)
        if (error != null) Log.w("WiiUSessionEngine", "Quick ${if (load) "load" else "save"}: $error")
        error == null
    }
    override suspend fun applyOption(key: String, value: String): Boolean = withContext(Dispatchers.IO) {
        val applied = session?.setOption(key, value) == true
        if (applied && key == "aspect_ratio") stretch = value == "stretch"
        applied
    }

    @Volatile private var cheatFolder: File? = null
    override suspend fun replaceCheats(codes: List<CoreCheatCode>): Boolean = withContext(Dispatchers.IO) {
        val folder = cheatFolder ?: return@withContext codes.isEmpty()
        val cheats = codes.map { if (it.format == WiiUCheat.FORMAT) WiiUCheat.parse(it.code) else null }
        if (null in cheats) return@withContext false
        val written = runCatching { WiiUCheat.write(folder, WiiUCheat.merge(cheats.filterNotNull())) }.getOrNull() ?: return@withContext false
        session?.setOption(WiiUOptions.CHEATS, written.joinToString("\n") { it.absolutePath }) == true
    }

    private val performance = CorePerformanceSampler()
    private fun resetPerformance() = performance.reset()
    override fun frameCount(): Long = session?.stats?.frames ?: 0
    override fun performanceSnapshot(nowMillis: Long): CorePerformanceSnapshot? {
        val current = session ?: return null
        val stats = current.stats
        // Games choose 30 or 60 themselves and the core does not say which, so there is no target and no speed in percent.
        return performance.sample(nowMillis, stats.frames, null, current.isRunning, current.isPaused)?.copy(
            width = stats.width.takeIf { it > 0 }, height = stats.height.takeIf { it > 0 }, backend = "Vulkan",
            sizeIsRendered = true)
    }

    companion object {
        private const val PLAYERS = 4
        internal fun wiiUButton(button: EngineButton): Int = when (button) {
            EngineButton.A -> WiiUPad.A; EngineButton.B -> WiiUPad.B; EngineButton.X -> WiiUPad.X; EngineButton.Y -> WiiUPad.Y
            EngineButton.START, EngineButton.PLUS -> WiiUPad.PLUS; EngineButton.SELECT, EngineButton.MINUS -> WiiUPad.MINUS
            EngineButton.L -> WiiUPad.L; EngineButton.R -> WiiUPad.R
            EngineButton.L2 -> WiiUPad.ZL; EngineButton.R2, EngineButton.Z -> WiiUPad.ZR
            EngineButton.UP -> WiiUPad.UP; EngineButton.DOWN -> WiiUPad.DOWN
            EngineButton.LEFT -> WiiUPad.LEFT; EngineButton.RIGHT -> WiiUPad.RIGHT
            EngineButton.HOME -> WiiUPad.HOME; EngineButton.MIC -> WiiUPad.MIC
            EngineButton.L3 -> WiiUPad.STICK_L; EngineButton.R3 -> WiiUPad.STICK_R
            else -> 0 // only on a Wii Remote
        }
    }
}
