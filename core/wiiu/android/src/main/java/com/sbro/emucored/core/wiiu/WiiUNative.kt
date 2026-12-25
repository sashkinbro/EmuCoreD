// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import android.view.Surface

/** The JNI side of core/wiiu/bridge. Loaded in the ":wiiu" process only. */
internal object WiiUNative {
    /** Null when the library loaded, otherwise the reason. */
    val loadError: String? = try {
        System.loadLibrary("emucored_wiiu")
        null
    } catch (error: LinkageError) {
        error.message ?: error.javaClass.simpleName
    }

    @JvmStatic external fun setFolders(user: String, data: String, nativeLibraries: String, internal: String)
    /** { error, title id, name, region, format, version }; [iconOut] receives { width, height, ARGB pixels... }. */
    @JvmStatic external fun probe(path: String, iconOut: Array<IntArray?>?): Array<String>?
    @JvmStatic external fun option(key: String, value: String): Int
    @JvmStatic external fun describeOptions(): Array<String>
    /** Empty when the game runs. Blocks for the whole start. */
    @JvmStatic external fun start(path: String, extraTitles: Array<String>, paused: Boolean): String
    @JvmStatic external fun pause(paused: Boolean)
    /** Saves the game into the file or puts it back. Empty when it worked, see bridge/QuickSave.h for the rest. */
    @JvmStatic external fun quickState(path: String, load: Boolean): String
    @JvmStatic external fun stop(): Boolean
    @JvmStatic external fun tvSurface(surface: Surface?, width: Int, height: Int)
    @JvmStatic external fun tvSize(width: Int, height: Int)
    @JvmStatic external fun gamePadSurface(surface: Surface?, width: Int, height: Int)
    @JvmStatic external fun gamePadSize(width: Int, height: Int)
    @JvmStatic external fun pad(player: Int, buttons: Int, lx: Float, ly: Float, rx: Float, ry: Float)
    @JvmStatic external fun touch(x: Float, y: Float, down: Boolean)
    @JvmStatic external fun motion(timeNs: Long, gx: Float, gy: Float, gz: Float, ax: Float, ay: Float, az: Float)
    @JvmStatic external fun resetInput()
    @JvmStatic external fun speed(speed: Float): Boolean
    @JvmStatic external fun keyboardText(text: String, done: Boolean)
    @JvmStatic external fun keyboardCancel()
    /** { frames, fps, TV width, TV height }, null when no game runs. */
    @JvmStatic external fun stats(): DoubleArray?

    // ---- Called by the bridge ----
    @Volatile var events: ((type: Int, a: Int, b: Int, text: String) -> Unit)? = null
    @Volatile var documents: WiiUDocuments? = null

    @JvmStatic fun onEvent(type: Int, a: Int, b: Int, text: String) { events?.invoke(type, a, b, text) }
    @JvmStatic fun openDocument(path: String): Int = documents?.open(path) ?: -1
    @JvmStatic fun listDocuments(path: String): Array<String> = documents?.list(path) ?: emptyArray()
    @JvmStatic fun documentKind(path: String): Int = documents?.kind(path) ?: 0
}

/** In step with emucored::Event in WiiUBridge.h. */
object WiiUEvent {
    const val RUMBLE = 1
    const val KEYBOARD_SHOW = 2
    const val KEYBOARD_HIDE = 3
    const val GAME_EXITED = 4
    const val CORE_MESSAGE = 5
    const val PACK_APPLIED = 6
    const val DRIVER_FALLBACK = 7
    const val CHEATS_NOT_FOR_THIS_VERSION = 8
}
