// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.vb

import android.content.res.AssetManager
import android.view.Surface
import com.sbro.emucored.core.platform.CoreId
import com.sbro.emucored.core.platform.session.EngineButton
import com.sbro.emucored.core.platform.session.EngineLaunchRequest
import com.sbro.emucored.core.platform.session.ThreadedFrameSessionEngine
import java.io.File

/** All JNI calls, including open and teardown, run on the session's owned thread. */
class EcdVbSessionEngine : ThreadedFrameSessionEngine() {
 private var colours: VbColours? = null
 override val coreId = CoreId.ECD_VB
 override fun nativeOpen(request: EngineLaunchRequest, directory: File): Long {
  System.loadLibrary("emucored_vb")
  // A translated or changed game finds its colours by the name of the file.
  val handle = nativeCreate(request.context.assets,request.launchPath,File(directory,"battery.sav").absolutePath,
   File(request.sourceDisplayName).nameWithoutExtension,"")
  if (handle != 0L) colours = VbColours(nativeHasColourPack(handle)) { key, value -> nativeOption(handle,key,value) }
  return handle
 }
 override fun nativeClose(handle: Long) { colours = null; nativeDestroy(handle) }
 override fun nativeRunFrame(handle: Long): Boolean = nativeFrame(handle)
 override fun nativeFrameRate(handle: Long): Double = nativeRate()
 override fun nativePictureSize(handle: Long): Long = nativePicture(handle)
 override fun nativeAttachSurface(handle: Long, surface: Surface?, width: Int, height: Int) = nativeSurface(handle,surface)
 override fun nativeSetPaused(handle: Long, paused: Boolean) = nativePause(handle,paused)
 override fun nativeSetButton(handle: Long, player: Int, button: EngineButton, pressed: Boolean) = nativeButton(handle,player,button.ordinal,pressed)
 override val nativeSupportsAnalog: Boolean get() = true
 /** The app counts up as positive, the core down. */
 override fun nativeSetAnalog(handle: Long, player: Int, x: Float, y: Float, secondary: Boolean) = nativeAnalog(handle,player,x,-y,secondary)
 override fun nativeState(handle: Long, path: File, save: Boolean): Boolean = nativeStateFile(handle,path.absolutePath,save)
 override fun nativeApplyOption(handle: Long, key: String, value: String): Boolean = colours?.apply(key,value) ?: false
 override fun nativeFlushSave(handle: Long) = nativeFlushBattery(handle)
 override fun nativeReplaceCheats(handle: Long, formats: Array<String>, codes: Array<String>): Boolean = nativeCheats(handle,formats,codes)
 private external fun nativeCreate(assets: AssetManager?,path: String,battery: String,name: String,colourPack: String): Long
 private external fun nativeDestroy(handle: Long)
 private external fun nativeFrame(handle: Long): Boolean
 private external fun nativeRate(): Double
 private external fun nativePicture(handle: Long): Long
 private external fun nativeHasColourPack(handle: Long): Boolean
 private external fun nativeSurface(handle: Long,surface: Surface?)
 private external fun nativePause(handle: Long,paused: Boolean)
 private external fun nativeButton(handle: Long,player: Int,button: Int,pressed: Boolean)
 private external fun nativeAnalog(handle: Long,player: Int,x: Float,y: Float,secondary: Boolean)
 private external fun nativeStateFile(handle: Long,path: String,save: Boolean): Boolean
 private external fun nativeFlushBattery(handle: Long)
 private external fun nativeCheats(handle: Long,formats: Array<String>,codes: Array<String>): Boolean
 private external fun nativeOption(handle: Long,key: String,value: String): Boolean
}
