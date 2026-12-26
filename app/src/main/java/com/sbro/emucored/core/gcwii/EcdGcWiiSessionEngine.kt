// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.gcwii

import android.content.Context
import android.os.Handler
import android.os.Looper
import android.view.Surface
import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.platform.CoreId
import com.sbro.emucored.core.platform.session.CoreSessionEngine
import com.sbro.emucored.core.platform.session.CoreCheatCode
import com.sbro.emucored.core.platform.session.CoreCheatFormats
import com.sbro.emucored.core.platform.session.EngineButton
import com.sbro.emucored.core.platform.session.EngineLaunchRequest
import com.sbro.emucored.core.platform.session.EngineStartResult
import com.sbro.emucored.core.platform.session.NativeSessionOwnership
import com.sbro.emucored.core.platform.session.CorePerformanceSampler
import com.sbro.emucored.core.platform.session.CorePerformanceSnapshot
import java.io.File
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext

/** One ECD process runtime serves either GameCube or Wii in EmuCoreD's own UI. */
class EcdGcWiiSessionEngine : CoreSessionEngine {
    data class GameIdentity(val platform:ConsolePlatform,val gameId:String,val revision:Int?,val titleId:String?)
    override val coreId = CoreId.ECD_GCWII
    private val lifecycle = Mutex()
    private val performance = CorePerformanceSampler()
    private val performanceLock = Any()
    private var publishedPerformance: CorePerformanceSnapshot? = null
    private var publishedPerformanceAt = Long.MIN_VALUE
    private fun resetPerformance() = synchronized(performanceLock) {
        performance.reset()
        publishedPerformance = null
        publishedPerformanceAt = Long.MIN_VALUE
    }
    @Volatile private var ownsRuntime = false
    @Volatile private var starting = false
    @Volatile private var sessionLease: NativeSessionOwnership.Lease? = null
    @Volatile private var wii = false
    @Volatile private var profile = "nunchuk"
    /** The buttons and sticks belong to a GameCube controller, which many Wii games also take. */
    private val gameCubePad: Boolean get() = !wii || profile == "gamecube"
    val activeWiiProfile: String? get() = profile.takeIf { ownsRuntime && wii }
    @Volatile private var surface: Surface? = null
    @Volatile private var width = 0
    @Volatile private var height = 0
    override val isRunning: Boolean get() = owned(false) { EcdGcWiiNative.status() != 0 }
    override val isPaused: Boolean get() = owned(false) { EcdGcWiiNative.status() == 2 }

    private fun <T> owned(unavailable: T, action: () -> T): T =
        ownership.call(sessionLease, unavailable) { if (ownsRuntime) action() else unavailable }

    private suspend fun <T> ownedIo(unavailable: T, action: () -> T): T {
        val lease = sessionLease
        return withContext(Dispatchers.IO) {
            ownership.call(lease, unavailable) { if (ownsRuntime) action() else unavailable }
        }
    }

    override suspend fun start(request: EngineLaunchRequest): EngineStartResult {
        resetPerformance()
        var attemptedLease: NativeSessionOwnership.Lease? = null
        try {
            return startOwned(request) { attemptedLease = it }
        } catch (cancelled: CancellationException) {
            // Cancellation can be delivered only when a blocking native boot
            // returns to its caller. Release that attempt, never a later guest.
            stopLease(attemptedLease)
            throw cancelled
        }
    }

    private suspend fun startOwned(request: EngineLaunchRequest, claimed: (NativeSessionOwnership.Lease) -> Unit): EngineStartResult = withContext(Dispatchers.IO) {
        lifecycle.withLock {
            if (request.platform != ConsolePlatform.GAMECUBE && request.platform != ConsolePlatform.WII)
                return@withLock EngineStartResult.Failed("gcwii_platform_unsupported")
            if (!EcdGcWiiNative.available) return@withLock EngineStartResult.Failed("gcwii_native_unavailable")
            if (!EcdGcWiiServices.isReadableGamePath(request.launchPath))
                return@withLock EngineStartResult.Failed("gcwii_file_unreadable")
            val lease = ownership.claim() ?: return@withLock EngineStartResult.Failed("gcwii_session_busy")
            claimed(lease)
            sessionLease = lease
            starting = true
            touchPress.reset()
            triggers.reset()
            shakeButton = false
            shakeSensor = false
            shakeButtons.fill(false)
            moves.forEach(WiiMoves::reset)
            try {
                request.userDirectory.mkdirs()
                com.sbro.emucored.core.CoreFolders.adoptGcWiiConfig(request.userDirectory)
                val sys = installSystemData(request.context.applicationContext)
                EcdGcWiiServices.configure(request.context.applicationContext)
                wii = request.platform == ConsolePlatform.WII
                val controller = request.options["wii_profile"] ?: "nunchuk"
                // Held sideways it is still the plain remote; ECD turns its D-pad and its motion.
                profile = if (controller == "sideways") "remote" else controller
                motionMode = request.options["wii_motion"] ?: "shake"
                motionSensor = WiiMotionSensor(request.context.applicationContext,
                    { pressed -> owned(Unit) { shakeSensor = pressed; sendShake(0) } },
                    { x, y -> owned(Unit) { sendTilt(0, x, y) } }).takeIf { wii && profile != "classic" && profile != "gamecube" }
                // The shared launch layer materializes SAF URIs. Disc identity is
                // checked by ECD's actual volume parser, including RVZ/WIA.
                val detected = EcdGcWiiNative.probe(request.launchPath)
                if ((detected == 1 && wii) || (detected == 2 && !wii)) {
                    return@withLock EngineStartResult.Failed("gcwii_platform_mismatch")
                }
                if (wii && EcdGcWiiNative.needsKey(request.launchPath)) {
                    return@withLock EngineStartResult.Failed("wii_missing_common_key")
                }
                val options = request.options.toSortedMap().apply { remove("wii_motion") }
                check(com.sbro.emucored.core.GpuDriverRuntime.configureGcWii(request.context, request.platform,
                    request.identityPath, options["graphics_backend"].orEmpty().let { it.isEmpty() || it == "vulkan" }))
                // attachSurface delivers later changes itself (starting is set). The lock and the check
                // keep this thread from handing ECD a surface the UI has just destroyed.
                synchronized(surfaceLock) {
                    EcdGcWiiNative.surface(surface?.takeIf { it.isValid }, width, height)
                }
                val result = EcdGcWiiNative.start(request.launchPath, request.userDirectory.absolutePath,
                    sys.absolutePath, wii, request.startPaused, options.keys.toTypedArray(), options.values.toTypedArray())
                ownsRuntime = result == 0
                if (ownsRuntime && !request.startPaused) motionSensor?.start(motionMode)
                if (ownsRuntime) EngineStartResult.Started else {
                    EcdGcWiiNative.stop()
                    EngineStartResult.Failed(when (result) {
                        2 -> "gcwii_session_busy"
                        5 -> "gcwii_start_cancelled"
                        6 -> "gcwii_option_unsupported"
                        else -> "gcwii_boot_failed"
                    })
                }
            } catch (_: Exception) {
                EcdGcWiiNative.requestStop()
                EcdGcWiiNative.stop()
                EngineStartResult.Failed("gcwii_initialization_failed")
            } finally {
                starting = false
                if (!ownsRuntime) {
                    ownership.release(lease) {}
                    sessionLease = null
                }
            }
        }
    }
    override suspend fun pause() { resetPerformance(); motionSensor?.stop(); ownedIo(false) { EcdGcWiiNative.pause(true) } }
    override suspend fun resume() {
        resetPerformance()
        ownedIo(false) { EcdGcWiiNative.pause(false) }
        motionSensor?.start(motionMode)
    }
    override fun requestStop() {
        resetPerformance()
        ownership.call(sessionLease, Unit) { if (ownsRuntime || starting) EcdGcWiiNative.requestStop() }
    }
    override suspend fun stop() {
        val lease = sessionLease
        stopLease(lease)
    }

    private suspend fun stopLease(lease: NativeSessionOwnership.Lease?) {
        withContext(NonCancellable + Dispatchers.IO) {
            ownership.call(lease, Unit) { if (ownsRuntime || starting) EcdGcWiiNative.requestStop() }
            lifecycle.withLock {
                ownership.release(lease) {
                    motionSensor?.stop()
                    motionSensor = null
                    if (ownsRuntime) EcdGcWiiNative.stop()
                    ownsRuntime = false
                }
                if (sessionLease === lease) sessionLease = null
            }
        }
    }
    private val surfaceLock = Any()

    override fun attachSurface(surface: Surface?, width: Int, height: Int) = synchronized(surfaceLock) {
        this.surface = surface
        this.width = width.coerceAtLeast(0)
        this.height = height.coerceAtLeast(0)
        ownership.call(sessionLease, Unit) {
            if ((ownsRuntime || starting) && EcdGcWiiNative.available)
                EcdGcWiiNative.surface(surface, this.width, this.height)
        }
    }
    override fun setButton(player: Int, button: EngineButton, pressed: Boolean) {
        owned(Unit) { setOwnedButton(player, button, pressed) }
    }
    private fun setOwnedButton(player: Int, button: EngineButton, pressed: Boolean) {
        if (player !in 0..3) return
        val value = if (pressed) 1.0 else 0.0
        if (gameCubePad) when (button) {
            EngineButton.L, EngineButton.R -> { triggers.shoulder(player, button == EngineButton.R, pressed); return }
            EngineButton.L2, EngineButton.R2 -> { triggers.trigger(player, button == EngineButton.R2, pressed); return }
            else -> Unit
        }
        if (wii && !gameCubePad && profile != "classic" && WiiMove.of(button) != null) { move(player, button, pressed); return }
        val control = if (gameCubePad) gameCubeButton(button) else wiiButton(button, profile == "classic")
        if (control == SHAKE) {
            if (player == 0) shakeButton = pressed else shakeButtons[player] = pressed
            sendShake(player)
        } else if (control >= 0) EcdGcWiiNative.control(player, control, value)
        if (wii && profile == "classic" && (button == EngineButton.L || button == EngineButton.R))
            EcdGcWiiNative.control(player, if (button == EngineButton.L) 50 else 51, value)
    }
    private val triggers = GameCubeTriggers { player, right, pull, click ->
        EcdGcWiiNative.control(player, if (right) 13 else 12, pull.toDouble())
        EcdGcWiiNative.control(player, if (right) 11 else 10, if (click) 1.0 else 0.0)
    }
    override fun setTrigger(player: Int, right: Boolean, pull: Float) {
        owned(Unit) { if (gameCubePad) triggers.pull(player, right, pull) }
    }
    override fun setAnalog(player: Int, x: Float, y: Float, secondary: Boolean): Boolean = owned(false) {
        setOwnedAnalog(player, x, y, secondary)
    }
    private fun setOwnedAnalog(player: Int, x: Float, y: Float, secondary: Boolean): Boolean {
        if (player !in 0..3 || !x.isFinite() || !y.isFinite()) return false
        val control = stickControl(wii, profile, secondary)
        // Without an extension the left stick has nothing to move, so it tilts the remote.
        if (control < 0) { sendTilt(player, x.coerceIn(-1f, 1f), y.coerceIn(-1f, 1f)); return true }
        // The shared pad bridge already sends positive-up Y, which every ECD stick expects.
        // The native side fits the value to the stick's gate in one call.
        EcdGcWiiNative.stick(player, control, x.coerceIn(-1f, 1f).toDouble(), y.coerceIn(-1f, 1f).toDouble())
        return true
    }
    override fun setTouch(x: Int, y: Int, pressed: Boolean): Boolean = owned(false) {
        setOwnedTouch(x, y, pressed)
    }
    private val touchPress = WiiTouchPress(
        { delay, action -> val _ = Handler(Looper.getMainLooper()).postDelayed(action, delay) },
        { pressed -> owned(Unit) { EcdGcWiiNative.control(0, 18, if (pressed) 1.0 else 0.0) } }
    )
    @Volatile private var motionSensor: WiiMotionSensor? = null
    @Volatile private var motionMode = "shake"
    @Volatile private var shakeButton = false
    @Volatile private var shakeSensor = false
    /** The Nunchuk shakes along, as it does in two hands; its own button shakes it alone. */
    private fun sendShake(player: Int) {
        val shaken = (if (player == 0) shakeButton || shakeSensor else shakeButtons[player])
        EcdGcWiiNative.motion(player, WiiMove.SHAKE, if (shaken) 1.0 else 0.0)
        EcdGcWiiNative.motion(player, WiiMove.NUNCHUK_SHAKE, if (shaken || moves[player].at(WiiMove.NUNCHUK_SHAKE) != 0f) 1.0 else 0.0)
    }
    private val shakeButtons = BooleanArray(4)
    /** What the buttons and what the stick or the device's sensor do to the remote of each player. */
    private val moves = Array(4) { WiiMoves() }
    private fun sendTilt(player: Int, x: Float, y: Float) {
        moves[player].tilt(x, y)
        sendMove(player, WiiMove.TILT_X)
        sendMove(player, WiiMove.TILT_Y)
    }
    private fun sendMove(player: Int, control: Int) = EcdGcWiiNative.motion(player, control, moves[player].at(control).toDouble())
    private fun move(player: Int, button: EngineButton, pressed: Boolean) {
        val control = moves[player].press(button, pressed)
        if (control == WiiMove.NUNCHUK_SHAKE) sendShake(player) else sendMove(player, control)
    }
    private fun setOwnedTouch(x: Int, y: Int, pressed: Boolean): Boolean {
        if (gameCubePad || profile == "classic" || width <= 0 || height <= 0) return false
        if (pressed) {
            // A release carries no position: the pointer stays where the finger left it.
            EcdGcWiiNative.pointer(0, 2.0 * x / width - 1.0, 1.0 - 2.0 * y / height)
            touchPress.move(x, y, slop = width / 40)
        } else touchPress.release()
        return true
    }
    override fun setSpeed(multiplier: Float): Boolean = owned(false) { EcdGcWiiNative.speed(multiplier) }
    override suspend fun saveState(target: File): Boolean = ownedIo(false) {
        target.parentFile?.mkdirs()
        EcdGcWiiNative.state(target.absolutePath, true)
    }
    override suspend fun loadState(source: File): Boolean = ownedIo(false) {
        source.isFile && EcdGcWiiNative.state(source.absolutePath, false)
    }
    override suspend fun applyOption(key: String, value: String): Boolean {
        if (key == "wii_motion") {
            motionMode = value
            if (isRunning && !isPaused) motionSensor?.start(value)
            return true
        }
        return ownedIo(false) { EcdGcWiiNative.option(key, value) }
    }
    override fun frameCount(): Long = owned(0L) { EcdGcWiiNative.frames() }
    override fun performanceSnapshot(nowMillis: Long): CorePerformanceSnapshot? = synchronized(performanceLock) { owned(null) {
        val values = EcdGcWiiNative.performance()
        if (values == null || values.size != 6) { resetPerformance(); null } else {
            val sampled = performance.sample(nowMillis, values[0].toLong(), values[1], true, false)
            if (sampled == null) { publishedPerformance = null; null }
            else if (publishedPerformance != null && nowMillis >= publishedPerformanceAt && nowMillis - publishedPerformanceAt < 500)
                publishedPerformance
            else sampled.copy(
                // A 30 FPS game can still run at 100% emulated speed on a 60 Hz VI.
                speedPercent = values[2].takeIf { it.isFinite() && it >= 0 },
                width = values[3].toInt().takeIf { it > 0 },
                height = values[4].toInt().takeIf { it > 0 },
                backend = when (values[5].toInt()) { 1 -> "Vulkan"; 2 -> "OpenGL"; else -> null }
            ).also { publishedPerformance = it; publishedPerformanceAt = nowMillis }
        }
    } }
    override suspend fun replaceCheats(codes:List<CoreCheatCode>):Boolean {
        if(codes.size>4096 || codes.any{!CoreCheatFormats.accepts(coreId,it)})return false
        return ownedIo(false){EcdGcWiiNative.cheats(codes.map{it.format}.toTypedArray(),codes.map{it.code}.toTypedArray())}
    }

    companion object {
        private val ownership = NativeSessionOwnership()
        private val systemDataLock = Any()
        fun prepareSystemData(context: Context) { if (EcdGcWiiNative.available) installSystemData(context.applicationContext) }
        private fun installSystemData(context: Context): File = synchronized(systemDataLock) {
            val root = File(context.noBackupFilesDir, "gcwii-sys-413bd3dad")
            // Each ECD update left its previous 15 MB, 3000 file copy behind.
            context.noBackupFilesDir.listFiles { file -> file.isDirectory && (file.name.startsWith("gcwii-sys-") || file.name.startsWith("dolphin-sys-")) && file != root }
                ?.forEach { it.deleteRecursively() }
            val marker = File(root, ".ready")
            if (!marker.isFile) {
                fun copy(path: String, target: File) {
                    val children = context.assets.list(path).orEmpty()
                    if (children.isEmpty()) {
                        target.parentFile?.mkdirs()
                        context.assets.open(path).use { input -> target.outputStream().use { input.copyTo(it) } }
                    } else {
                        target.mkdirs()
                        children.forEach { copy("$path/$it", File(target, it)) }
                    }
                }
                copy("Sys", root)
                marker.writeText("413bd3dad")
            }
            root
        }
        /** Uses ECD's decompressor and disc headers, never the game filename. */
        fun probePlatform(path: String): ConsolePlatform? = if (!EcdGcWiiNative.available) null else when (EcdGcWiiNative.probe(path)) {
            1 -> ConsolePlatform.GAMECUBE
            2 -> ConsolePlatform.WII
            else -> null
        }
        fun probeGameIdentity(path:String):GameIdentity? {
            if(!EcdGcWiiNative.available)return null
            val values=EcdGcWiiNative.probeIdentity(path)?:return null
            if(values.size!=4)return null
            val platform=runCatching{ConsolePlatform.valueOf(values[0])}.getOrNull()?:return null
            return GameIdentity(platform,values[1],values[2].toIntOrNull(),values[3].takeIf{it.isNotBlank()})
        }
        /** Past ECD's own touch controls: sent to our motion device instead. */
        internal const val SHAKE = 1000
        /** ECD's X control of a stick (Y is the next one), or -1 when this controller has no such stick. */
        internal fun stickControl(wii: Boolean, profile: String, secondary: Boolean): Int = when {
            !wii || profile == "gamecube" -> if (secondary) 16 else 14
            profile == "classic" -> if (secondary) 54 else 52
            secondary -> 29 // Wii remote pointer; the primary stick is the Nunchuk.
            profile == "nunchuk" -> 33
            else -> -1
        }
        internal fun gameCubeButton(button: EngineButton): Int = when (button) {
            EngineButton.A -> 0; EngineButton.B -> 1; EngineButton.X -> 2; EngineButton.Y -> 3
            EngineButton.Z, EngineButton.SELECT -> 4; EngineButton.START -> 5
            EngineButton.UP -> 6; EngineButton.DOWN -> 7; EngineButton.LEFT -> 8; EngineButton.RIGHT -> 9
            EngineButton.L, EngineButton.L2 -> 10; EngineButton.R, EngineButton.R2 -> 11
            else -> -1
        }
        internal fun wiiButton(button: EngineButton, classic: Boolean): Int = if (classic) when (button) {
            EngineButton.A -> 35; EngineButton.B -> 36; EngineButton.X -> 37; EngineButton.Y -> 38
            EngineButton.L2 -> 39; EngineButton.R2, EngineButton.Z -> 40
            EngineButton.START, EngineButton.PLUS -> 41; EngineButton.SELECT, EngineButton.MINUS -> 42
            EngineButton.HOME -> 43; EngineButton.UP -> 44; EngineButton.DOWN -> 45
            EngineButton.LEFT -> 46; EngineButton.RIGHT -> 47; EngineButton.L -> 48; EngineButton.R -> 49
            else -> -1
        } else when (button) {
            EngineButton.A -> 18; EngineButton.B -> 19; EngineButton.ONE, EngineButton.X -> 20
            EngineButton.TWO, EngineButton.Y -> 21; EngineButton.START, EngineButton.PLUS -> 22
            EngineButton.SELECT, EngineButton.MINUS -> 23; EngineButton.HOME -> 24
            EngineButton.UP -> 25; EngineButton.DOWN -> 26; EngineButton.LEFT -> 27; EngineButton.RIGHT -> 28
            EngineButton.C, EngineButton.L -> 31; EngineButton.Z, EngineButton.R, EngineButton.L2 -> 32
            EngineButton.R2 -> SHAKE
            else -> -1 // no such button, or a move of the remote: see WiiMove
        }
    }
}
