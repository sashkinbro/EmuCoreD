// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.platform.session

import android.view.Surface
import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.ConsoleImageAccess
import com.sbro.emucored.core.ConsoleImageParts
import com.sbro.emucored.core.CoreRuntime
import com.sbro.emucored.core.DocumentPathResolver
import com.sbro.emucored.core.platform.CoreId
import org.json.JSONObject
import java.io.File
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.Job
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock

/** App-facing owner for the additional engines while DS/3DS keep their established bridge. */
object AdditionalConsoleSession {
    private val _notices = MutableSharedFlow<String>(extraBufferCapacity = 8)
    /** Codes of things the running core wants the player to know. */
    val notices: SharedFlow<String> = _notices.asSharedFlow()
    private val host = CoreSessionHost(onNotice = { _notices.tryEmit(it) })
    private val lifecycle = Mutex()
    private var image: ConsoleImageAccess.Image? = null
    private val pad = ConsolePadState()
    private val sticks = ConsoleStickState()
    private val rightPad = RightPadDirections()
    @Volatile private var startingJob: Job? = null
    @Volatile private var request: EngineLaunchRequest? = null
    /** Why the last [start] returned false; null after a successful one. */
    @Volatile var startFailure: String? = null
        private set
    val isActive: Boolean get() = startingJob != null || host.session != null
    val isRunning: Boolean get() = host.session?.isRunning == true
    val platform: ConsolePlatform? get() = host.session?.platform ?: request?.platform
    val session: CoreSessionHost.Session? get() = host.session
    /** The guest ended without a stop request: its core gave up on the game. */
    val stoppedByCore: Boolean get() = host.session?.stoppedByCore == true
    val stopReason: String? get() = host.session?.failure
    val activeWiiControllerProfile: String? get() =
        (host.session?.engine as? com.sbro.emucored.core.gcwii.EcdGcWiiSessionEngine)?.activeWiiProfile
    val activeIdentityPath: String? get() = request?.identityPath.takeIf { isActive }
    fun performanceMetricsSnapshot(): CorePerformanceSnapshot? =
        host.session?.performanceSnapshot(android.os.SystemClock.elapsedRealtime())

    suspend fun start(launch: EngineLaunchRequest): Boolean = lifecycle.withLock {
        if (isActive) return@withLock false
        startingJob = currentCoroutineContext()[Job]
        request = launch
        startFailure = null
        pad.reset()
        sticks.reset()
        rightPad.reset()
        try {
            val opensDocuments = launch.platform.core == CoreId.ECD_GCWII || launch.platform.core == CoreId.ECD_WIIU
            val document = if (opensDocuments &&
                !ConsoleImageParts.isMultipart(launch.sourceDisplayName)
            ) DocumentPathResolver.openablePath(launch.context, launch.launchPath).takeIf { it.startsWith("content://") }
            else null
            if (document != null) {
                // ECD and the Wii U core own SAF access through their Android file layer. Keeping
                // the document URI preserves the grant and avoids a multi-GB copy.
                image = null
                request = launch.copy(launchPath = document)
            } else {
                val prepared = ConsoleImageAccess.prepare(
                    launch.context,
                    launch.launchPath,
                    materializeContent = !opensDocuments
                ) ?: run {
                    startFailure = "image_unreadable"
                    releaseImage(); return@withLock false
                }
                image = prepared
                request = launch.copy(launchPath = prepared.path, sourceDisplayName = prepared.displayName)
            }
            val result = host.start(request!!)
            startFailure = (result as? EngineStartResult.Failed)?.reason
            val started = result == EngineStartResult.Started
            if (started) {
                host.session?.let { guest -> pad.replay(guest::setButton) }
                CoreRuntime.replayAdditionalInput()
            } else if (host.session == null) releaseImage()
            started
        } catch (error: Throwable) {
            if (host.session == null) releaseImage()
            throw error
        } finally {
            startingJob = null
        }
    }
    fun attachSurface(surface: Surface?, width: Int, height: Int) = host.attachSurface(surface, width, height)
    fun attachSecondarySurface(surface: Surface?, width: Int, height: Int) = host.attachSecondarySurface(surface, width, height)
    suspend fun pause() { GuestRumble.shared.setPaused(true); host.session?.pause() }
    suspend fun resume() { host.session?.resume(); GuestRumble.shared.setPaused(false) }
    fun requestStop() { startingJob?.cancel(); host.requestStop() }
    suspend fun stop() {
        requestStop()
        lifecycle.withLock { withContext(NonCancellable) { host.stop(); GuestRumble.shared.reset(); releaseImage() } }
    }
    private fun releaseImage() { image?.close(); image = null; request = null }

    fun stateFile(slot: Int): File? {
        val launch = request ?: return null
        return ConsoleSessionStorage.stateFile(launch.context.filesDir, launch.platform, launch.identityPath, slot)
    }

    suspend fun saveState(slot: Int): Boolean = withContext(Dispatchers.IO) {
        val guest = host.session ?: return@withContext false
        val launch = request ?: return@withContext false
        val file = ConsoleSessionStorage.stateFile(launch.context.filesDir, launch.platform, launch.identityPath, slot)
        ConsoleStateSlotTransaction.save(file, guest::saveState) { staged ->
            JSONObject().put("platform", launch.platform.name).put("gamePath", launch.identityPath)
                .put("title", File(launch.sourceDisplayName).nameWithoutExtension)
                .put("slot", slot).put("savedAt", System.currentTimeMillis())
                .put("core", launch.platform.core.name)
                .put("sha256", com.sbro.emucored.data.SaveStateFileIntegrity.sha256(staged))
        }
    }
    suspend fun loadState(slot: Int): Boolean {
        val guest = host.session ?: return false
        return stateFile(slot)?.let { ConsoleStateSlotTransaction.load(it, guest::loadState) } ?: false
    }

    fun setPadButtons(player: Int, activeLow: Int) {
        val guest = host.session
        pad.update(player, activeLow, guest?.isRunning == true) { p, button, pressed -> guest?.setButton(p, button, pressed) }
    }
    fun setPadAnalog(player: Int, lx: Int, ly: Int, rx: Int, ry: Int) {
        val guest = host.session?.takeIf { it.isRunning } ?: return
        sticks.update(player, lx, ly, rx, ry) { p, x, y, secondary ->
            if (secondary && guest.platform == ConsolePlatform.VB) rightPad.update(p, x, y, guest::setButton)
            else guest.setAnalog(p, x, y, secondary)
        }
    }
    fun setTrigger(player: Int, right: Boolean, pull: Float) { host.session?.setTrigger(player, right, pull) }
    fun setTimeControl(mode: Int, fastForwardSpeed: Float) {
        val guest = host.session ?: return
        guest.setSpeed(if (mode == 1) fastForwardSpeed.coerceIn(0.25f, 4f) else 1f)
        guest.setRewinding(mode == 2)
    }

}
