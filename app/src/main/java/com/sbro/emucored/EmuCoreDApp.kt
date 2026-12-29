// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored

import android.app.Application
import android.os.Build
import android.view.contentcapture.ContentCaptureManager
import androidx.annotation.RequiresApi
import com.sbro.emucored.core.AppAnalytics
import com.sbro.emucored.core.AppIconManager
import com.sbro.emucored.core.AppMotion
import com.sbro.emucored.core.BackupSessionGate
import com.sbro.emucored.core.CrashLogger
import com.sbro.emucored.core.DeviceGpuInfoProvider
import com.sbro.emucored.core.EmulatorBridge
import com.sbro.emucored.core.StaleTemporaryFiles
import com.sbro.emucored.core.gcwii.EcdGcWiiServices
import com.sbro.emucored.data.AppPreferences
import com.sbro.emucored.data.PlayTimeRepository
import com.sbro.emucored.data.PlayTimeWrites
import com.sbro.emucored.data.drive.DriveBackupArchive
import com.sbro.emucored.data.drive.DriveBackupException
import com.sbro.emucored.data.drive.DriveBackupWork
import com.sbro.emucored.discord.DiscordIntegration
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch

class EmuCoreDApp : Application() {
    internal val applicationScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)

    companion object {
        @Volatile
        internal var instance: EmuCoreDApp? = null
            private set
    }

    @RequiresApi(Build.VERSION_CODES.P)
    override fun onCreate() {
        super.onCreate()
        instance = this
        // The Discord SDK helper and the Wii U core must not initialize the emulator-side application graph.
        if (getProcessName().endsWith(":discord") || getProcessName().endsWith(":wiiu")) return
        // CrashLogger must be the very first thing — it catches crashes in all subsequent init steps
        CrashLogger.init(this)
        // For the system's suggestions Compose looks through all elements of the screen whenever one moves, so it did
        // for every picture while a finger was on the stick.
        @Suppress("DEPRECATION")
        getSystemService(ContentCaptureManager::class.java)?.isContentCaptureEnabled = false
        com.sbro.emucored.core.gcwii.GcWiiKeyFolder.path = com.sbro.emucored.core.keys.ConsoleKeyFiles.wiiFolder(this).absolutePath
        // Close play sessions a killed process left open, at their last heartbeat. Queued on the
        // play-time writer ahead of any new session; sessions of this process are never touched.
        val processStartedAtMs = System.currentTimeMillis()
        PlayTimeWrites.scope.launch {
            val _ = runCatching { PlayTimeRepository(this@EmuCoreDApp).recoverOpenSessions(processStartedAtMs) }
        }
        applicationScope.launch {
            val _ = runCatching { StaleTemporaryFiles.delete(cacheDir, StaleTemporaryFiles.processStartedAtMs()) }
        }
        if (DriveBackupArchive.hasPendingRecovery(this)) applicationScope.launch {
            try { BackupSessionGate.whileStopped { DriveBackupArchive(this@EmuCoreDApp).recoverPending() } }
            catch (cancelled: CancellationException) { throw cancelled }
            catch (error: Exception) {
                // VM startup performs the same recovery under the gate before it can open cards.
                if ((error as? DriveBackupException)?.reason != "busy") {
                    android.util.Log.w("DriveBackup", "Pending restore recovery will be retried before VM startup")
                }
            }
        }
        AppMotion.install(this, AppPreferences(this).getAnimationSpeedsSync())
        AppAnalytics.initialize(this)
        applicationScope.launch {
            try {
                DeviceGpuInfoProvider.preload(this@EmuCoreDApp)
            } catch (cancelled: CancellationException) {
                throw cancelled
            } catch (error: Exception) {
                android.util.Log.w("DeviceGpu", "GPU profile preload failed", error)
            }
        }
        AppIconManager.applyProIcon(this, AppPreferences(this).getProUnlockedSync())
        DriveBackupWork.resumePending(this)
        EcdGcWiiServices.initialize(this)
        EmulatorBridge.initializeOnce(this)
        DiscordIntegration.initialize(this)
    }
}
