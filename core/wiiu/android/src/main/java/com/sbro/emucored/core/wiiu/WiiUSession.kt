// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import android.os.RemoteException
import android.view.Surface

data class WiiULaunch(
    val path: String,
    /** Holds keys.txt, otp.bin, graphicPacks and the console's storage (mlc01). */
    val userDirectory: String,
    /** Updates and add-ons that lie outside the console's storage. */
    val extraTitles: List<String> = emptyList(),
    val options: Map<String, String> = emptyMap(),
    val paused: Boolean = false
)

data class WiiUStats(val frames: Long = 0, val fps: Double = 0.0, val width: Int = 0, val height: Int = 0)

/** One connection to one process of the core. */
interface WiiULink {
    val service: IWiiUService
    /** Waits for the process to end. */
    fun awaitDeath(timeoutMillis: Long): Boolean
    /** Lets go; a process that has played ends by itself then. */
    fun close()
    fun kill()
}

/** Answers of [IWiiUService.open]. */
object WiiUOpen {
    const val READY = 0
    /** A game runs in this process: leave it alone. */
    const val BUSY = 1
    /** Used up: end this process and take a new one. */
    const val USED = 2
}

/** Gives out processes. Replaced in tests. */
fun interface WiiUHost {
    /** A process that has not played yet, its folder set. Null when there is none to be had. Blocks. */
    fun connect(userDirectory: String, forGame: Boolean, onDied: () -> Unit): WiiULink?
}

/** One game in one process. Calls block and belong on a worker thread, except input, sizes and [requestStop]. */
class WiiUSession(private val host: WiiUHost, private val listener: Listener, private val times: Times = Times()) {
    interface Listener {
        fun onRumble(player: Int, strength: Float) = Unit
        /** The game waits for text; answer with [WiiUSession.sendKeyboardText]. [maxLength] 0: no limit. */
        fun onKeyboard(text: String, maxLength: Int) = Unit
        fun onKeyboardClosed() = Unit
        /** What the core would show in a message box, in English. */
        fun onCoreMessage(text: String) = Unit
        /** The pack and preset now in use, or null when nothing on disk fits the option. */
        fun onGraphicPack(description: String?) = Unit
        fun onDriverFallback() = Unit
        /** So many of the cheats found nothing to change: they are for another version of the game. */
        fun onCheatsNotForThisVersion(count: Int) = Unit
        /** The game is over without [WiiUSession.stop]; [failure] is null when it quit by itself. */
        fun onEnded(failure: String?) = Unit
    }
    data class Times(val start: Long = 180_000, val stop: Long = 10_000, val exit: Long = 3_000)

    private val state = WiiUSessionState()
    @Volatile private var link: WiiULink? = null
    @Volatile private var paused = false
    @Volatile var stats = WiiUStats()
        private set
    @Volatile var lastCoreMessage: String? = null
        private set
    private val surfaces = Any()
    private var tv = Screen()
    private var gamePad = Screen()
    private class Screen(val surface: Surface? = null, val width: Int = 0, val height: Int = 0)

    val isRunning: Boolean get() = state.phase == WiiUPhase.RUNNING
    val isPaused: Boolean get() = isRunning && paused
    /** Set when the start failed or the process died. */
    val failure: String? get() = state.failure

    private val callback = object : IWiiUCallback.Stub() {
        override fun onStarted(error: String?) { state.started(error?.ifEmpty { null }) }
        override fun onStats(frames: Long, fps: Double, width: Int, height: Int) { stats = WiiUStats(frames, fps, width, height) }
        override fun onStopped() { state.stopped() }
        override fun onEvent(type: Int, a: Int, b: Int, text: String?) {
            when (type) {
                WiiUEvent.RUMBLE -> listener.onRumble(a, b.coerceIn(0, 255) / 255f)
                WiiUEvent.KEYBOARD_SHOW -> listener.onKeyboard(text.orEmpty(), a)
                WiiUEvent.KEYBOARD_HIDE -> listener.onKeyboardClosed()
                WiiUEvent.CORE_MESSAGE -> { lastCoreMessage = text; listener.onCoreMessage(text.orEmpty()) }
                WiiUEvent.PACK_APPLIED -> listener.onGraphicPack(text.takeIf { a == 1 })
                WiiUEvent.DRIVER_FALLBACK -> listener.onDriverFallback()
                WiiUEvent.CHEATS_NOT_FOR_THIS_VERSION -> listener.onCheatsNotForThisVersion(a)
                WiiUEvent.GAME_EXITED -> if (state.exited()) listener.onEnded(null)
            }
        }
    }

    private fun died() {
        val wasRunning = isRunning
        if (state.died() && wasRunning) listener.onEnded(state.failure)
    }

    /** A dead process shows here before Android reports it. */
    private fun <T> call(otherwise: T, action: IWiiUService.() -> T): T {
        val service = link?.service ?: return otherwise
        return try {
            service.action()
        } catch (_: RemoteException) {
            died()
            otherwise
        }
    }

    /** Null when the game runs, otherwise one of [WiiUErrors]. Call once. */
    fun start(launch: WiiULaunch): String? {
        if (!state.begin()) return WiiUErrors.SESSION_BUSY
        paused = launch.paused
        val connected = host.connect(launch.userDirectory, true, ::died)
        if (connected == null) state.started(WiiUErrors.NATIVE_UNAVAILABLE)
        else {
            synchronized(surfaces) {
                link = connected
                if (tv.surface != null) call(Unit) { setTvSurface(tv.surface, tv.width, tv.height) }
                if (gamePad.surface != null) call(Unit) { setGamePadSurface(gamePad.surface, gamePad.width, gamePad.height) }
            }
            val options = WiiUOptions.resolve(launch.options)
            if (state.phase != WiiUPhase.STARTING) connected.kill() // stopped while the process came up
            else call(Unit) {
                start(launch.path, launch.extraTitles.toTypedArray(), options.keys.toTypedArray(), options.values.toTypedArray(),
                    paused, callback)
            }
            if (!state.awaitNot(WiiUPhase.STARTING, times.start)) state.started(WiiUErrors.START_TIMEOUT)
        }
        if (isRunning) return null
        val reason = state.failure ?: WiiUErrors.START_CANCELLED
        stop()
        return reason
    }

    fun setPaused(value: Boolean) {
        paused = value
        call(Unit) { setPaused(value) }
    }

    /** Null when it worked, otherwise what the core says. Takes a second or two. */
    fun quickState(path: String, load: Boolean): String? {
        val error = call("busy") { quickState(path, load) }.ifEmpty { return null }
        if (error == "failed") link?.kill() // half of the old game and half of the new one: it can't go on
        return error
    }

    fun requestStop() {
        val starting = state.phase == WiiUPhase.STARTING
        if (!state.stopRequested()) return
        // a start cannot be interrupted, and there is nothing to save yet
        if (starting) link?.kill() else call(Unit) { stop() }
    }

    /** Saves are written and the process is gone when this returns. */
    fun stop() {
        requestStop()
        val ending = link ?: return
        state.awaitNot(WiiUPhase.STOPPING, times.stop)
        ending.close()
        if (!ending.awaitDeath(times.exit)) {
            ending.kill()
            ending.awaitDeath(times.exit)
        }
        state.stopped()
        synchronized(surfaces) { link = null }
    }

    /** Null takes the surface away and returns once the core has let go of it. */
    fun attachTv(surface: Surface?, width: Int, height: Int) = synchronized(surfaces) {
        val same = surface != null && surface === tv.surface
        tv = Screen(surface, width, height)
        if (same) call(Unit) { setTvSize(width, height) } else call(Unit) { setTvSurface(surface, width, height) }
    }
    fun attachGamePad(surface: Surface?, width: Int, height: Int) = synchronized(surfaces) {
        val same = surface != null && surface === gamePad.surface
        gamePad = Screen(surface, width, height)
        if (same) call(Unit) { setGamePadSize(width, height) } else call(Unit) { setGamePadSurface(surface, width, height) }
    }

    /** True when the value is taken over now; false when it is unknown or needs a new start. */
    fun setOption(key: String, value: String): Boolean = call(false) { setOption(key, value) == APPLIED }
    /** 0.5, 1, 2 and 4 only. */
    fun setSpeed(speed: Float): Boolean = call(false) { setSpeed(speed) }

    fun sendPad(player: Int, buttons: Int, lx: Float, ly: Float, rx: Float, ry: Float) =
        call(Unit) { setPad(player, buttons, lx, ly, rx, ry) }
    /** 0..1 on the GamePad's screen. */
    fun sendTouch(x: Float, y: Float, down: Boolean) = call(Unit) { setTouch(x, y, down) }
    fun resetInput() = call(Unit) { resetInput() }
    fun sendKeyboardText(text: String, done: Boolean) = call(Unit) { setKeyboardText(text, done) }
    fun cancelKeyboard() = call(Unit) { cancelKeyboard() }

    private companion object { const val APPLIED = 0 }
}
