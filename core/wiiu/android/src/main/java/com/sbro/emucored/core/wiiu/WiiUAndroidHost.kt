// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.ServiceConnection
import android.os.IBinder
import android.os.Process
import android.os.RemoteException
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean

/** Binds [WiiUService]. Never call from the main thread: Android answers there. */
class WiiUAndroidHost(context: Context) : WiiUHost {
    private val context = context.applicationContext

    override fun connect(userDirectory: String, forGame: Boolean, onDied: () -> Unit): WiiULink? {
        // The second try gets a fresh process after a used one was sent away.
        repeat(2) {
            val link = Link(context, onDied)
            if (!link.bind()) { link.close(); return null }
            val answer = try { link.service.open(userDirectory, forGame) } catch (_: RemoteException) { WiiUOpen.USED }
            if (answer == WiiUOpen.READY) { link.reportDeath = true; return link }
            link.close()
            if (answer == WiiUOpen.BUSY) return null
            link.kill()
            link.awaitDeath(3_000)
        }
        return null
    }

    private class Link(private val context: Context, private val onDied: () -> Unit) : WiiULink, ServiceConnection {
        private val connected = CountDownLatch(1)
        private val dead = CountDownLatch(1)
        private val bound = AtomicBoolean(false)
        private var remote: IWiiUService? = null
        private var pid = 0
        @Volatile var reportDeath = false
        override val service: IWiiUService get() = checkNotNull(remote)

        fun bind(): Boolean {
            bound.set(true)
            if (!context.bindService(Intent(context, WiiUService::class.java), this, Context.BIND_AUTO_CREATE or Context.BIND_IMPORTANT))
                return false
            if (!connected.await(15, TimeUnit.SECONDS)) return false
            return try { remote?.let { pid = it.processId() } != null } catch (_: RemoteException) { false }
        }

        override fun onServiceConnected(name: ComponentName, binder: IBinder) {
            if (remote != null) return // Android has started a new process for us; this link belongs to the first
            try { binder.linkToDeath(::died, 0) } catch (_: RemoteException) { died() }
            remote = IWiiUService.Stub.asInterface(binder)
            connected.countDown()
        }
        override fun onServiceDisconnected(name: ComponentName) = died()
        override fun onBindingDied(name: ComponentName) = died()
        override fun onNullBinding(name: ComponentName) = connected.countDown()

        private fun died() {
            if (dead.count == 0L) return
            dead.countDown()
            close() // or Android would start the process again
            if (reportDeath) onDied()
        }

        override fun awaitDeath(timeoutMillis: Long): Boolean = dead.await(timeoutMillis, TimeUnit.MILLISECONDS)
        override fun close() { if (bound.compareAndSet(true, false)) context.unbindService(this) }
        /** The process belongs to this app, so Android lets us end it. */
        override fun kill() { if (pid > 0 && pid != Process.myPid() && dead.count > 0) Process.killProcess(pid) }
    }
}
