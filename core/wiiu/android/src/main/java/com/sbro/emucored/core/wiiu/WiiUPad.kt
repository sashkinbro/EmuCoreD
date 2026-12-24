// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

/** One bit per button, in the order of the tables in WiiUInput.cpp. [MIC] exists on the GamePad only. */
object WiiUPad {
    const val A = 1 shl 0
    const val B = 1 shl 1
    const val X = 1 shl 2
    const val Y = 1 shl 3
    const val L = 1 shl 4
    const val R = 1 shl 5
    const val ZL = 1 shl 6
    const val ZR = 1 shl 7
    const val PLUS = 1 shl 8
    const val MINUS = 1 shl 9
    const val HOME = 1 shl 10
    const val UP = 1 shl 11
    const val DOWN = 1 shl 12
    const val LEFT = 1 shl 13
    const val RIGHT = 1 shl 14
    const val STICK_L = 1 shl 15
    const val STICK_R = 1 shl 16
    const val MIC = 1 shl 17
}

/** Where a touch on a surface lands on the GamePad's screen. */
object WiiUTouchArea {
    /** 0..1 in both directions, or null beside the picture, which the core centres at 16:9 unless it is stretched. */
    fun toGamePad(x: Float, y: Float, width: Int, height: Int, stretch: Boolean): Pair<Float, Float>? {
        if (width <= 0 || height <= 0) return null
        var pictureWidth = width.toFloat()
        var pictureHeight = height.toFloat()
        if (!stretch) {
            if (width * 9L > height * 16L) pictureWidth = height * 16f / 9f else pictureHeight = width * 9f / 16f
        }
        val touchX = (x - (width - pictureWidth) / 2) / pictureWidth
        val touchY = (y - (height - pictureHeight) / 2) / pictureHeight
        return if (touchX in 0f..1f && touchY in 0f..1f) touchX to touchY else null
    }
}
