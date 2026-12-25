// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import android.app.Service
import android.content.Context
import android.content.Intent
import android.os.Bundle
import android.os.IBinder
import android.os.Process
import android.os.RemoteException
import android.view.Surface
import java.io.File
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

/** Owns the core. Lives in the ":wiiu" process, plays one game and then ends that process. */
class WiiUService : Service() {
    private val worker = Executors.newSingleThreadExecutor { Thread(it, "WiiU-Start") }
    private val timer = Executors.newSingleThreadScheduledExecutor { Thread(it, "WiiU-Stats") }
    private var userDirectory: String? = null
    @Volatile private var played = false
    @Volatile private var running = false
    @Volatile private var stopping = false
    @Volatile private var paused = false
    @Volatile private var unbound = false
    @Volatile private var motionWanted = true
    @Volatile private var callback: IWiiUCallback? = null
    private val motion by lazy {
        WiiUMotion(this) { time, gyro, accel -> WiiUNative.motion(time, gyro[0], gyro[1], gyro[2], accel[0], accel[1], accel[2]) }
    }

    override fun onBind(intent: Intent?): IBinder = binder
    override fun onUnbind(intent: Intent?): Boolean {
        // The app let go. A game that still runs is ended properly first; that also covers the app's own death.
        unbound = true
        if (running) stopGame() else if (played) exit()
        return false
    }

    private inline fun report(action: IWiiUCallback.() -> Unit) {
        try { callback?.action() } catch (_: RemoteException) { }
    }
    private fun updateMotion() = motion.listen(running && !stopping && !paused && motionWanted)

    private fun exit() { Process.killProcess(Process.myPid()) }

    private fun stopGame() {
        synchronized(this) { if (stopping) return; stopping = true }
        updateMotion()
        Thread({
            if (running) WiiUNative.stop()
            running = false
            report { onStopped() }
            // the app unbinds now; if it cannot any more, this ends the process all the same
            if (unbound) exit()
            timer.schedule(::exit, 2, TimeUnit.SECONDS)
        }, "WiiU-Stop").start()
    }

    private val binder = object : IWiiUService.Stub() {
        override fun processId(): Int = Process.myPid()

        override fun open(directory: String, forGame: Boolean): Int = synchronized(this@WiiUService) {
            val playing = played && !stopping
            if (WiiUNative.loadError != null || stopping) return WiiUOpen.USED
            if (userDirectory != null && userDirectory != directory || forGame && played)
                return if (playing) WiiUOpen.BUSY else WiiUOpen.USED
            if (userDirectory != null) return WiiUOpen.READY
            userDirectory = directory
            File(directory).mkdirs()
            WiiUNative.documents = WiiUDocuments(contentResolver)
            WiiUNative.setFolders(directory, installData(this@WiiUService).absolutePath, applicationInfo.nativeLibraryDir,
                File(noBackupFilesDir, "wiiu-driver").absolutePath)
            WiiUOpen.READY
        }

        override fun probe(path: String, icon: Boolean): Bundle {
            check(userDirectory != null)
            val iconOut = if (icon) arrayOfNulls<IntArray>(1) else null
            return WiiUTitleInfo.toBundle(WiiUNative.probe(WiiUDocuments.toCorePath(path), iconOut), iconOut?.get(0))
        }

        override fun start(path: String, extraTitles: Array<String>, keys: Array<String>, values: Array<String>,
                           startPaused: Boolean, callback: IWiiUCallback) {
            this@WiiUService.callback = callback
            paused = startPaused
            synchronized(this@WiiUService) {
                if (played || userDirectory == null) { report { onStarted(WiiUErrors.SESSION_BUSY) }; return }
                played = true
            }
            WiiUNative.events = { type, a, b, text -> report { onEvent(type, a, b, text) } }
            worker.execute {
                keys.forEachIndexed { i, key -> setOption(key, values[i]) }
                val error = WiiUNative.start(WiiUDocuments.toCorePath(path), extraTitles.map(WiiUDocuments::toCorePath).toTypedArray(), startPaused)
                running = error.isEmpty()
                if (running) {
                    WiiUNative.pause(paused) // may have changed since
                    updateMotion()
                    timer.scheduleWithFixedDelay({
                        WiiUNative.stats()?.let { report { onStats(it[0].toLong(), it[1], it[2].toInt(), it[3].toInt()) } }
                    }, 0, 100, TimeUnit.MILLISECONDS)
                }
                report { onStarted(error) }
            }
        }

        override fun setPaused(value: Boolean) {
            paused = value
            if (running) WiiUNative.pause(value)
            updateMotion()
        }
        override fun quickState(path: String, load: Boolean): String = if (running && !stopping) WiiUNative.quickState(path, load) else "busy"
        override fun stop() = stopGame()

        override fun setOption(key: String, value: String): Int {
            val result = WiiUNative.option(key, value)
            if (key == "motion") { motionWanted = value == "true"; updateMotion() }
            return result
        }
        override fun setSpeed(speed: Float): Boolean = WiiUNative.speed(speed)

        override fun setTvSurface(surface: Surface?, width: Int, height: Int) {
            WiiUNative.tvSurface(surface, width, height)
            surface?.release() // the bridge holds its own reference
        }
        override fun setGamePadSurface(surface: Surface?, width: Int, height: Int) {
            WiiUNative.gamePadSurface(surface, width, height)
            surface?.release()
        }
        override fun setTvSize(width: Int, height: Int) = WiiUNative.tvSize(width, height)
        override fun setGamePadSize(width: Int, height: Int) = WiiUNative.gamePadSize(width, height)

        override fun setPad(player: Int, buttons: Int, leftX: Float, leftY: Float, rightX: Float, rightY: Float) {
            if (running) WiiUNative.pad(player, buttons, leftX, leftY, rightX, rightY)
        }
        override fun setTouch(x: Float, y: Float, down: Boolean) { if (running) WiiUNative.touch(x, y, down) }
        override fun resetInput() { if (running) WiiUNative.resetInput() }
        override fun setKeyboardText(text: String, done: Boolean) { if (running) WiiUNative.keyboardText(text, done) }
        override fun cancelKeyboard() { if (running) WiiUNative.keyboardCancel() }
    }

    private companion object {
        /** Tied to the pinned core: change it together with the submodule. */
        const val DATA_VERSION = "fe6cb383"

        /** The core opens its profiles and fonts as ordinary files. */
        fun installData(context: Context): File {
            val root = File(context.noBackupFilesDir, "wiiu-data-$DATA_VERSION")
            val ready = File(root, ".ready")
            if (ready.isFile) return root
            context.noBackupFilesDir.listFiles { file -> file.name.startsWith("wiiu-data-") }?.forEach { it.deleteRecursively() }
            fun copy(path: String, target: File) {
                val children = context.assets.list(path).orEmpty()
                if (children.isEmpty()) {
                    target.parentFile?.mkdirs()
                    context.assets.open(path).use { input -> target.outputStream().use { input.copyTo(it) } }
                } else children.forEach { copy("$path/$it", File(target, it)) }
            }
            copy("wiiu", root)
            ready.createNewFile()
            return root
        }
    }
}
