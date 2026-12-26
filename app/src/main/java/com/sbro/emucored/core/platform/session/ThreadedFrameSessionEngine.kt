// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.platform.session

import android.view.Surface
import java.io.File
import java.security.MessageDigest
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

/** Common lifecycle for framebuffer cores; all native operations use one owner. */
abstract class ThreadedFrameSessionEngine : CoreSessionEngine {
    protected var nativeHandle = 0L; private set
    @Volatile private var surface: Surface? = null
    @Volatile private var width = 0
    @Volatile private var height = 0
    @Volatile private var actualFrameRate: Double? = null
    @Volatile private var picture = 0L
    private var framesSincePictureSize = 0
    private var framesSinceSaveFlush = 0
    private val metrics = CorePerformanceSampler()
    private val buttons = FrameButtonLatch { player, button, pressed ->
        nativeSetButton(nativeHandle, player, button, pressed)
    }
    private val sticks = LatestStickPosition()
    private val worker = OwnedCoreThread("EmuCore-frame", {
        val ok = nativeRunFrame(nativeHandle)
        if (ok) buttons.frameFinished()
        // Some games change their picture size as they run, and the statistics are read a few times a second.
        if (ok && ++framesSincePictureSize >= 15) {
            framesSincePictureSize = 0
            picture = nativePictureSize(nativeHandle)
        }
        if (ok && ++framesSinceSaveFlush >= 1800) {
            framesSinceSaveFlush = 0
            nativeFlushSave(nativeHandle)
        }
        ok
    },
        { nativeFrameRate(nativeHandle).also { actualFrameRate = it.takeIf { rate -> rate.isFinite() && rate > 0 } } }, {
            if (nativeHandle != 0L) nativeClose(nativeHandle)
            nativeHandle = 0L
            actualFrameRate = null
            picture = 0L
            framesSinceSaveFlush = 0
            metrics.reset()
        }, { pace -> val _ = nativeApplyOption(nativeHandle, "output_pace", pace.toString()) })
    final override val isRunning: Boolean get() = worker.isRunning
    final override val isPaused: Boolean get() = worker.isPaused

    final override suspend fun start(request: EngineLaunchRequest): EngineStartResult {
        metrics.reset()
        actualFrameRate = null
        framesSinceSaveFlush = 0
        if (request.platform.core != coreId) return EngineStartResult.Failed("unsupported_platform")
        worker.hintContext = request.context
        var failureReason = "core_load_failed"
        val started = worker.start({
            validateLaunch(request)?.let { failureReason = it; return@start false }
            val identity = MessageDigest.getInstance("SHA-256").digest(request.identityPath.toByteArray(Charsets.UTF_8))
                .joinToString("") { "%02x".format(it.toInt() and 255) }
            val directory = File(request.userDirectory, "${request.platform.id}/$identity")
            check(directory.isDirectory || directory.mkdirs())
            buttons.reset()
            sticks.reset()
            nativeHandle = nativeOpen(request, directory)
            if (nativeHandle == 0L) false else {
                if (!request.options.all { (key, value) -> nativeApplyOption(nativeHandle, key, value) }) {
                    failureReason = "core_option_unsupported"
                    return@start false
                }
                nativeAttachSurface(nativeHandle, surface, width, height)
                nativeSetPaused(nativeHandle, request.startPaused)
                true
            }
        }, request.startPaused)
        return if (started) EngineStartResult.Started else EngineStartResult.Failed(failureReason)
    }
    final override suspend fun pause() = worker.pause {
        metrics.reset()
        nativeSetPaused(nativeHandle, true)
        nativeFlushSave(nativeHandle)
        framesSinceSaveFlush = 0
    }
    final override suspend fun resume() = worker.resume { metrics.reset(); nativeSetPaused(nativeHandle, false) }
    final override fun requestStop() { metrics.reset(); worker.requestStop() }
    final override suspend fun stop() = worker.stop()
    final override fun attachSurface(surface: Surface?, width: Int, height: Int) {
        this.surface = surface; this.width = width; this.height = height
        if (surface == null && worker.isRunning) {
            val latch = CountDownLatch(1)
            val queued = worker.post(onComplete = { latch.countDown() }) {
                if (nativeHandle != 0L) nativeAttachSurface(nativeHandle, null, 0, 0)
            }
            if (queued) {
                val _ = runCatching { latch.await(500L, TimeUnit.MILLISECONDS) }
            }
        } else {
            worker.post {
                if (nativeHandle != 0L) nativeAttachSurface(nativeHandle, surface, width, height)
            }
        }
    }
    final override fun setButton(player: Int, button: EngineButton, pressed: Boolean) {
        worker.post { buttons.set(player, button, pressed) }
    }
    final override fun setAnalog(player: Int, x: Float, y: Float, secondary: Boolean): Boolean {
        if (!nativeSupportsAnalog || player !in 0..3 || !x.isFinite() || !y.isFinite() || !worker.isRunning) return false
        val slot = player * 2 + if (secondary) 1 else 0
        // A gamepad reports up to a thousand positions a second, and the core sees one per frame.
        if (sticks.put(slot, x.coerceIn(-1f, 1f), y.coerceIn(-1f, 1f))) {
            worker.post { sticks.take(slot) { px, py -> nativeSetAnalog(nativeHandle, player, px, py, secondary) } }
        }
        return true
    }
    final override fun setSpeed(multiplier: Float): Boolean {
        if (!multiplier.isFinite() || multiplier !in 0.25f..4f) return false
        worker.speed = multiplier
        // The output plays the sound at the new speed and draws no more than the display shows.
        worker.post { if (nativeHandle != 0L) { val _ = nativeApplyOption(nativeHandle, "output_speed", multiplier.toString()) } }
        return true
    }
    final override fun setRewinding(held: Boolean) {
        worker.post { if (nativeHandle != 0L) { val _ = nativeApplyOption(nativeHandle, "rewinding", held.toString()) } }
    }
    final override suspend fun saveState(target: File): Boolean = worker.call(false) { nativeState(nativeHandle, target, true) }
    final override suspend fun loadState(source: File): Boolean = worker.call(false) { nativeState(nativeHandle, source, false) }
    final override suspend fun applyOption(key: String, value: String): Boolean = worker.call(false) { nativeApplyOption(nativeHandle, key, value) }
    final override suspend fun replaceCheats(codes: List<CoreCheatCode>): Boolean {
        if (codes.size > 4096 || codes.any { !CoreCheatFormats.accepts(coreId, it) }) return false
        return worker.call(false) { nativeReplaceCheats(nativeHandle, codes.map { it.format }.toTypedArray(), codes.map { it.code }.toTypedArray()) }
    }
    final override fun frameCount(): Long = worker.frames
    final override fun performanceSnapshot(nowMillis: Long): CorePerformanceSnapshot? =
        metrics.sample(nowMillis, worker.frames, actualFrameRate, worker.isRunning, worker.isPaused)?.let {
            val size = picture
            if (size == 0L) it
            else it.copy(width = pictureWidth(size), height = pictureHeight(size), sizeIsRendered = true)
        }

    protected abstract fun nativeOpen(request: EngineLaunchRequest, directory: File): Long
    /** Runs on the owned worker before native allocation, never on the UI thread. */
    protected open fun validateLaunch(request: EngineLaunchRequest): String? = null
    protected abstract fun nativeClose(handle: Long)
    protected abstract fun nativeRunFrame(handle: Long): Boolean
    protected abstract fun nativeFrameRate(handle: Long): Double
    /** The picture the core drew last, see [pictureSize]; 0: not known. Runs on the owned worker. */
    protected open fun nativePictureSize(handle: Long): Long = 0L
    protected abstract fun nativeAttachSurface(handle: Long, surface: Surface?, width: Int, height: Int)
    protected abstract fun nativeSetPaused(handle: Long, paused: Boolean)
    protected abstract fun nativeSetButton(handle: Long, player: Int, button: EngineButton, pressed: Boolean)
    protected open val nativeSupportsAnalog: Boolean get() = false
    protected open fun nativeSetAnalog(handle: Long, player: Int, x: Float, y: Float, secondary: Boolean) = Unit
    protected abstract fun nativeState(handle: Long, path: File, save: Boolean): Boolean
    protected abstract fun nativeApplyOption(handle: Long, key: String, value: String): Boolean
    protected open fun nativeFlushSave(handle: Long) = Unit
    protected open fun nativeReplaceCheats(handle: Long, formats: Array<String>, codes: Array<String>): Boolean = codes.isEmpty()
}
