package com.sbro.emucored.core

import com.sbro.emucored.data.GamePlatform
import com.sbro.emucored.data.GameMenuTabId
import com.sbro.emucored.data.GameMenuSectionId
import org.junit.Assert.*
import org.junit.Test

class PlatformUiCapabilitiesTest {
    @Test fun dsMenusUseDsRenderersAndResolutionLimitBeforeSessionStarts() {
        val capabilities = PlatformUiCapabilities.forGame("/games/Mario.NDS")
        assertEquals(listOf(13, 14), capabilities.rendererIds)
        assertEquals(13, capabilities.normalizeRenderer(13))
        assertEquals(13, capabilities.normalizeRenderer(12))
        assertEquals(10, capabilities.maxUpscaleMultiplier(10))
        assertFalse(capabilities.supportsN3dsOptions)
        assertFalse(capabilities.supportsAnalogControls)
        assertTrue(capabilities.supportsInternalUpscaling(14))
        assertFalse(capabilities.supportsInternalUpscaling(13))
        assertFalse(capabilities.supportsInternalUpscaling(12))
    }

    @Test fun threeDsMenusRetainHardwareRenderersAndCoreOptions() {
        val capabilities = PlatformUiCapabilities.forGame("/games/Mario.3ds")
        assertEquals(listOf(12, 14), capabilities.rendererIds)
        assertEquals(14, capabilities.normalizeRenderer(13))
        assertEquals(12, capabilities.normalizeRenderer(12))
        assertEquals(10, capabilities.maxUpscaleMultiplier(10))
        assertTrue(capabilities.supportsN3dsOptions)
        assertTrue(capabilities.supportsAnalogControls)
    }

    @Test fun cachedPlatformIdentifiesOpaqueDocumentPaths() {
        assertFalse(PlatformUiCapabilities.forGame("content://provider/document/123", GamePlatform.NDS).supportsN3dsOptions)
        assertTrue(PlatformUiCapabilities.forGame(null).supportsN3dsOptions)
    }

    @Test fun allNineCoresExposeTheirImplementedTypedCheatsAndDsStillHidesN3dsAudioCpu() {
        val ds = PlatformUiCapabilities.forGame("content://provider/document/Game%2Ends")
        val threeDs = PlatformUiCapabilities.forGame("/games/Game.3ds")
        for (platform in GamePlatform.entries) {
            assertEquals(platform.name, platform != GamePlatform.N64,
                PlatformUiCapabilities.forGame(null, platform).supportsGameMenuTab(GameMenuTabId.CHEATS))
            assertTrue(platform.name, PlatformUiCapabilities.forGame(null, platform).supportsGameMenuSection(GameMenuSectionId.EMULATION_PERFORMANCE))
        }
        assertTrue(threeDs.supportsGameMenuTab(GameMenuTabId.CHEATS))
        assertTrue(ds.supportsGameMenuTab(GameMenuTabId.SESSION))
        assertTrue(ds.supportsGameMenuTab(GameMenuTabId.CONTROLS))
        assertTrue(ds.supportsGameMenuTab(GameMenuTabId.GRAPHICS))
        assertFalse(ds.supportsGameMenuSection(GameMenuSectionId.EMULATION_CPU))
        assertFalse(ds.supportsGameMenuSection(GameMenuSectionId.EMULATION_AUDIO))
        assertTrue(ds.supportsGameMenuSection(GameMenuSectionId.EMULATION_CHEATS))
        assertTrue(ds.supportsGameMenuSection(GameMenuSectionId.SAVE_STATES))
        assertTrue(threeDs.supportsGameMenuSection(GameMenuSectionId.EMULATION_CPU))
        assertTrue(threeDs.supportsGameMenuTab(GameMenuTabId.SHADERS))
        assertTrue(threeDs.supportsGameMenuSection(GameMenuSectionId.SHADERS_LIBRARY))
        assertFalse(ds.supportsGameMenuTab(GameMenuTabId.SHADERS))
        assertFalse(ds.supportsGameMenuSection(GameMenuSectionId.SHADERS_LIBRARY))
    }
}
