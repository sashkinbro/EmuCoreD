// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: LicenseRef-EmuCoreD-Proprietary
package com.sbro.emucored.core.ds

import android.util.Log
import android.view.Surface
import androidx.annotation.Keep
import com.sbro.emucored.core.platform.session.GuestRumble

@Keep
object EmuCoreDsNative {
    private const val TAG = "EmuCoreDsNative"

    @Volatile
    var isLoaded: Boolean = false
        private set

    init {
        try {
            System.loadLibrary("emucored_ds")
            isLoaded = true
        } catch (error: UnsatisfiedLinkError) {
            Log.e(TAG, "Unable to load libemucored_ds.so", error)
            isLoaded = false
        }
    }

    /** Called by the emulation thread when the motor of the Rumble Pak starts or stops. */
    @JvmStatic
    fun onRumble(on: Boolean) = GuestRumble.shared.set(0, if (on) 1f else 0f)

    external fun nativeGetVersion(): String
    external fun nativeStart(romPath: String, sramPath: String, userDir: String, startPaused: Boolean = false): Boolean
    external fun nativeRequestStop()
    external fun nativeStop()
    external fun nativeReset()
    external fun nativeIsRunning(): Boolean
    external fun nativeSurfaceChanged(surface: Surface)
    external fun nativeSurfaceDestroyed()
    external fun nativeSecondarySurfaceChanged(surface: Surface)
    external fun nativeSecondarySurfaceDestroyed()
    external fun nativeSetSwapScreens(swap: Boolean)
    external fun nativeSetScreenLayout(mode: Int)
    external fun nativeGetFrameCount(): Long
    external fun nativeSetKeyMask(mask: Int)
    external fun nativeTouch(x: Int, y: Int)
    external fun nativeReleaseTouch()
    external fun nativeSetRenderScale(scale: Int)
    external fun nativeSetPaused(paused: Boolean)
    external fun nativeSetRenderer(renderer: Int)
    external fun nativeSetVolume(volume: Float)
    external fun nativeSetSpeed(speed: Float)
    external fun nativeSetBlowing(blowing: Boolean)
    external fun nativeIsGuestStopped(): Boolean
    external fun nativeConfigureGpuDriver(tmp: String?, hook: String?, directory: String?, name: String?)
    external fun nativeIsCustomGpuDriverActive(): Boolean
    external fun nativeSaveState(path: String): Boolean
    external fun nativeLoadState(path: String): Boolean
    external fun nativeReplaceCheats(formats:Array<String>,codes:Array<String>):Boolean
}
