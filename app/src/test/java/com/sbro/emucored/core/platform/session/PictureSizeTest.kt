package com.sbro.emucored.core.platform.session

import org.junit.Assert.assertEquals
import org.junit.Test

class PictureSizeTest {
    @Test fun widthAndHeightComeBackUnchanged() {
        for ((width, height) in listOf(160 to 144, 256 to 240, 512 to 478, 3200 to 2400)) {
            val size = pictureSize(width, height)
            assertEquals(width, pictureWidth(size))
            assertEquals(height, pictureHeight(size))
        }
    }

    @Test fun missingPictureIsZero() {
        assertEquals(0L, pictureSize(0, 240))
        assertEquals(0L, pictureSize(256, 0))
        assertEquals(0L, pictureSize(-1, -1))
    }
}
