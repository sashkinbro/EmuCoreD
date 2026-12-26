// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.nes

import android.view.Surface
import com.sbro.emucored.core.platform.CoreId
import com.sbro.emucored.core.platform.session.EngineButton
import com.sbro.emucored.core.platform.session.EngineLaunchRequest
import com.sbro.emucored.core.platform.session.ThreadedFrameSessionEngine
import com.sbro.emucored.core.platform.session.pictureSize
import java.io.File

/** All JNI calls, including open and teardown, run on the session's owned thread. */
class EcdNesSessionEngine : ThreadedFrameSessionEngine() {
 override val coreId = CoreId.ECD_NES
 override fun validateLaunch(request: EngineLaunchRequest): String? =
  NesFirmwarePolicy.failureReason(request.launchPath, request.userDirectory)
 override fun nativeOpen(request: EngineLaunchRequest, directory: File): Long {
  System.loadLibrary("emucored_nes")
  return nativeCreate(request.launchPath,File(directory,"battery.sav").absolutePath,request.platform.name,
   File(request.userDirectory, "firmware/disksys.rom").absolutePath)
 }
 override fun nativeClose(handle: Long) = nativeDestroy(handle)
 override fun nativeRunFrame(handle: Long): Boolean = nativeFrame(handle)
 override fun nativeFrameRate(handle: Long): Double = nativeRate(handle)
 override fun nativePictureSize(handle: Long): Long = pictureSize(256, 240)
 override fun nativeAttachSurface(handle: Long, surface: Surface?, width: Int, height: Int) = nativeSurface(handle,surface)
 override fun nativeSetPaused(handle: Long, paused: Boolean) = nativePause(handle,paused)
 override fun nativeSetButton(handle: Long, player: Int, button: EngineButton, pressed: Boolean) = nativeButton(handle,player,button.ordinal,pressed)
 override fun nativeState(handle: Long, path: File, save: Boolean): Boolean = nativeStateFile(handle,path.absolutePath,save)
 override fun nativeApplyOption(handle: Long, key: String, value: String): Boolean = nativeOption(handle,key,value)
 override fun nativeFlushSave(handle: Long) = nativeFlushBattery(handle)
 override fun nativeReplaceCheats(handle: Long, formats: Array<String>, codes: Array<String>): Boolean = nativeCheats(handle,formats,codes)
 private external fun nativeFlushBattery(handle: Long)
 private external fun nativeCheats(handle: Long, formats: Array<String>, codes: Array<String>): Boolean
 private external fun nativeCreate(path: String,battery: String,platform: String,firmware: String): Long
 private external fun nativeDestroy(handle: Long)
 private external fun nativeFrame(handle: Long): Boolean
 private external fun nativeRate(handle: Long): Double
 private external fun nativeSurface(handle: Long,surface: Surface?)
 private external fun nativePause(handle: Long,paused: Boolean)
 private external fun nativeButton(handle: Long,player: Int,button: Int,pressed: Boolean)
 private external fun nativeStateFile(handle: Long,path: String,save: Boolean): Boolean
 private external fun nativeOption(handle: Long,key: String,value: String): Boolean
}
