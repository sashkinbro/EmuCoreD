// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.n64

import android.view.Surface
import com.sbro.emucored.core.platform.CoreId
import com.sbro.emucored.core.platform.session.EngineButton
import com.sbro.emucored.core.platform.session.EngineLaunchRequest
import com.sbro.emucored.core.platform.session.GuestRumble
import com.sbro.emucored.core.platform.session.ThreadedFrameSessionEngine
import java.io.File

class EcdN64SessionEngine : ThreadedFrameSessionEngine() {
    override val coreId = CoreId.ECD_N64
    override val nativeSupportsAnalog = true
    override fun nativeOpen(request: EngineLaunchRequest, directory: File): Long {
        val entries = request.options.entries.toList()
        return EcdN64Native.nativeCreate(request.launchPath, directory.absolutePath,
            entries.map { it.key }.toTypedArray(), entries.map { it.value }.toTypedArray())
    }
    override fun nativeClose(handle: Long) = EcdN64Native.nativeDestroy(handle)
    override fun nativeRunFrame(handle: Long): Boolean {
        val ran = EcdN64Native.nativeFrame(handle)
        val motors = EcdN64Native.nativeRumble(handle)
        if (motors >= 0) GuestRumble.shared.setPacked(motors)
        return ran
    }
    override fun nativeFrameRate(handle: Long) = EcdN64Native.nativeRate(handle)
    override fun nativePictureSize(handle: Long) = EcdN64Native.nativePicture(handle)
    override fun nativeAttachSurface(handle: Long, surface: Surface?, width: Int, height: Int) = EcdN64Native.nativeSurface(handle, surface)
    override fun nativeSetPaused(handle: Long, paused: Boolean) = EcdN64Native.nativePause(handle, paused)
    override fun nativeSetButton(handle: Long, player: Int, button: EngineButton, pressed: Boolean) =
        EcdN64Native.nativeButton(handle, player, button.ordinal, pressed)
    override fun nativeSetAnalog(handle: Long, player: Int, x: Float, y: Float, secondary: Boolean) =
        EcdN64Native.nativeAnalog(handle, player, x, y, secondary)
    override fun nativeState(handle: Long, path: File, save: Boolean) = EcdN64Native.nativeStateFile(handle, path.absolutePath, save)
    override fun nativeApplyOption(handle: Long, key: String, value: String) = EcdN64Native.nativeOption(handle, key, value)
    override fun nativeFlushSave(handle: Long) = EcdN64Native.nativeFlushSave(handle)
}
