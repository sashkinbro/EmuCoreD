package com.sbro.emucored.core

import org.junit.Assert.assertEquals
import org.junit.Test

class AnalyticsDimensionsTest {
    @Test
    fun `free text never gets into an event`() {
        assertEquals("unknown", AnalyticsDimensions.sanitizeFailureReason("/sdcard/My Game.iso"))
        assertEquals("unknown", AnalyticsDimensions.sanitizeLaunchType("My Game"))
        assertEquals("unknown", AnalyticsDimensions.sanitizeSaveStateAction("slot of My Game"))
    }

    @Test
    fun `reasons and renderers the game screen reports are known`() {
        listOf("console_not_recognized", "image_unreadable", "core_start_failed").forEach {
            assertEquals(it, AnalyticsDimensions.sanitizeFailureReason(it))
        }
        assertEquals("software", AnalyticsDimensions.renderer(13))
        assertEquals("vulkan", AnalyticsDimensions.renderer(RendererDefaults.VULKAN))
    }
}
