// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: LicenseRef-EmuCoreD-Proprietary
package com.sbro.emucored.core

import com.sbro.emucored.core.CameraSettingsStore.CameraConfig
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class CameraSettingsStoreTest {
    @Test fun aChosenPictureReachesTheCoreAndTheRestStaysBlank() {
        val values = CameraSettingsStore.coreValues(listOf(
            CameraConfig(enabled = true, imagePath = "content://a", flip = CameraSettingsStore.FLIP_VERTICAL),
            CameraConfig(enabled = false, imagePath = "content://b"),
            CameraConfig(enabled = true, imagePath = null)
        ))
        assertEquals("image", values["camera_outer_right_name"])
        assertEquals("2", values["camera_outer_right_flip"])
        assertEquals(0, CameraSettingsStore.slotOf(requireNotNull(values["camera_outer_right_config"])))
        for (name in listOf("inner", "outer_left")) {
            assertEquals("blank", values["camera_${name}_name"])
            assertEquals("", values["camera_${name}_config"])
        }
        assertNull(CameraSettingsStore.slotOf("/sdcard/picture.png"))
        assertNull(CameraSettingsStore.slotOf("camera-slot-3"))
    }

    @Test fun aPhotoIsReadNoLargerThanNeeded() {
        assertEquals(1, CameraSettingsStore.sampleSize(640, 480, 640, 480))
        assertEquals(8, CameraSettingsStore.sampleSize(8000, 6000, 640, 480))
        assertEquals(1, CameraSettingsStore.sampleSize(100, 100, 640, 480))
    }

    @Test fun theCoreReadsTheKeysThatAreWritten() {
        val root = generateSequence(File("").absoluteFile) { it.parentFile }.first { File(it, "settings.gradle.kts").isFile }
        val source = File(root, "core/n3ds/ecd/src/android/app/src/main/jni/config.cpp").readText()
        CameraSettingsStore.coreValues(emptyList()).keys.forEach { assertTrue(it, "HKeys::$it" in source) }
    }
}
