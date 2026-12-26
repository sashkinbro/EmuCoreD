// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.n64

import android.view.Surface

/** Native calls are confined to the session's single owner thread. */
internal object EcdN64Native {
    init { System.loadLibrary("emucored_n64") }

    external fun apiVersion(): Int
    external fun nativeCreate(path: String, directory: String, keys: Array<String>, values: Array<String>): Long
    external fun nativeDestroy(handle: Long)
    external fun nativeFrame(handle: Long): Boolean
    /** Motor strengths of the four players, one byte each, or -1 when none changed since the last call. */
    external fun nativeRumble(handle: Long): Long
    external fun nativeRate(handle: Long): Double
    external fun nativePicture(handle: Long): Long
    external fun nativeSurface(handle: Long, surface: Surface?)
    external fun nativePause(handle: Long, paused: Boolean)
    external fun nativeButton(handle: Long, player: Int, button: Int, pressed: Boolean)
    external fun nativeAnalog(handle: Long, player: Int, x: Float, y: Float, secondary: Boolean)
    external fun nativeStateFile(handle: Long, path: String, save: Boolean): Boolean
    external fun nativeOption(handle: Long, key: String, value: String): Boolean
    external fun nativeFlushSave(handle: Long)
}
