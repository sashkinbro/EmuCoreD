package com.sbro.emucored.core.platform

import org.junit.Assert.*
import org.junit.Test

class CoreCapabilitiesTest {
    @Test fun dsKeepsSoftwareDefaultAndVulkanForUpscaling() {
        val ds = CoreCapabilities.forPlatform(ConsolePlatform.NDS)
        assertEquals(listOf(13, 14), ds.rendererIds)
        assertEquals(13, ds.defaultRenderer)
        assertEquals(10, ds.maxInternalScale(14))
        assertEquals(1, ds.maxInternalScale(13))
        assertFalse(ds.supportsN3dsOptions)
        assertTrue(ds.supportsScreenSwap)
        assertEquals(2, ds.screenCount)
    }

    @Test fun threeDsRetainsBothHardwareRenderersAndItsOwnOptions() {
        val threeDs = CoreCapabilities.forPlatform(ConsolePlatform.N3DS)
        assertEquals(listOf(12, 14), threeDs.rendererIds)
        assertEquals(14, threeDs.defaultRenderer)
        assertTrue(threeDs.supportsN3dsOptions)
        assertTrue(threeDs.supportsScreenSwap)
    }

    @Test fun packagedAdaptersExposeOnlyTheirOwnVideoAndInputCapabilities() {
        listOf(ConsolePlatform.GAMECUBE, ConsolePlatform.WII).forEach { platform ->
            val capabilities = CoreCapabilities.forPlatform(platform)
            assertEquals(listOf(14, 12), capabilities.rendererIds)
            assertEquals(14, capabilities.defaultRenderer)
            assertEquals(10, capabilities.maxInternalScale(14))
            assertTrue(capabilities.supportsAnalogControls)
            assertFalse(capabilities.supportsScreenSwap)
        }
        listOf(ConsolePlatform.GBA, ConsolePlatform.GB, ConsolePlatform.GBC, ConsolePlatform.NES, ConsolePlatform.SNES,
            ConsolePlatform.VB).forEach { platform ->
            val capabilities = CoreCapabilities.forPlatform(platform)
            assertEquals(listOf(13), capabilities.rendererIds)
            assertFalse(capabilities.supportsAnalogControls)
            assertFalse(capabilities.supportsN3dsOptions)
            assertFalse(capabilities.supportsMappedAction("swap_screens"))
            assertTrue(capabilities.supportsMappedAction("a"))
        }
    }

    @Test fun virtualBoyMapsItsSecondDpadAndNoStick() {
        val vb = CoreCapabilities.forPlatform(ConsolePlatform.VB)
        assertEquals(1, vb.screenCount)
        listOf("a", "b", "l", "r", "start", "select", "dpad_left", "right_stick_up", "right_stick_down", "right_stick_left", "right_stick_right")
            .forEach { assertTrue(it, vb.supportsMappedAction(it)) }
        listOf("x", "y", "zl", "zr", "home", "left_stick_up").forEach { assertFalse(it, vb.supportsMappedAction(it)) }
    }

    @Test fun unsupportedRendererCannotAcquireAnUpscalingCapability() {
        assertEquals(1, CoreCapabilities.forPlatform(ConsolePlatform.NDS).maxInternalScale(12))
        assertEquals(1, CoreCapabilities.forPlatform(ConsolePlatform.N3DS).maxInternalScale(13))
    }

    @Test fun dsMappingOffersPhysicalDsButtonsAndImplementedFrontendShortcuts() {
        val ds = CoreCapabilities.forPlatform(ConsolePlatform.NDS)
        listOf("a", "b", "x", "y", "l", "r", "zr", "start", "select", "dpad_up", "quick_save", "quick_load", "swap_screens")
            .forEach { assertTrue(it, ds.supportsMappedAction(it)) }
        listOf("zl", "home", "rewind", "fast_forward", "right_stick_up", "left_stick_down")
            .forEach { assertFalse(it, ds.supportsMappedAction(it)) }
        assertTrue(CoreCapabilities.forPlatform(ConsolePlatform.GBA).supportsMappedAction("a"))
        assertFalse(CoreCapabilities.forPlatform(ConsolePlatform.GBA).supportsMappedAction("x"))
    }
}
