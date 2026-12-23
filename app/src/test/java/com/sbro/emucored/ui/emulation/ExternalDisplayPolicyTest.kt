package com.sbro.emucored.ui.emulation

import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.platform.ConsoleSettingsPolicy
import com.sbro.emucored.core.platform.SettingsCategory
import com.sbro.emucored.data.AppPreferences
import com.sbro.emucored.data.GamePlatform
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ExternalDisplayPolicyTest {
    @Test fun ignoresHostAndPrivateDisplays() {
        val displays = listOf(
            DisplayDescriptor(0, isValid = true, isPresentation = false, isPrivate = false, isVirtual = false, 2000, 3200, "Built-in"),
            DisplayDescriptor(2, isValid = true, isPresentation = true, isPrivate = true, isVirtual = false, 1920, 1080, "Private"),
            DisplayDescriptor(3, isValid = false, isPresentation = true, isPrivate = false, isVirtual = false, 1920, 1080, "Invalid")
        )
        assertNull(selectSecondaryDisplay(displays, hostDisplayId = 0))
    }

    @Test fun selectsNonVirtualPresentationBeforeVirtualOverlay() {
        val displays = listOf(
            DisplayDescriptor(0, isValid = true, isPresentation = false, isPrivate = false, isVirtual = false, 2000, 3200, "Built-in"),
            DisplayDescriptor(1, isValid = true, isPresentation = true, isPrivate = false, isVirtual = true, 1280, 720, "Overlay #1"),
            DisplayDescriptor(2, isValid = true, isPresentation = true, isPrivate = false, isVirtual = false, 1920, 1080, "HDMI")
        )
        assertEquals(2, selectSecondaryDisplay(displays, hostDisplayId = 0)?.displayId)
    }

    @Test fun dualScreenHandheldSupportsLaunchingOnSecondaryScreen() {
        val displays = listOf(
            DisplayDescriptor(0, isValid = true, isPresentation = false, isPrivate = false, isVirtual = false, 1920, 1080, "Top Lid"),
            DisplayDescriptor(1, isValid = true, isPresentation = true, isPrivate = false, isVirtual = false, 1240, 1080, "Bottom Lid")
        )
        assertEquals(0, selectSecondaryDisplay(displays, hostDisplayId = 1)?.displayId)
        assertEquals(1, selectSecondaryDisplay(displays, hostDisplayId = 0)?.displayId)
    }

    @Test fun unmarkedBuiltInScreenIsTakenAfterMarkedOnes() {
        val main = DisplayDescriptor(0, isValid = true, isPresentation = false, isPrivate = false, isVirtual = false, 1920, 1080, "Main")
        val lower = DisplayDescriptor(1, isValid = true, isPresentation = false, isPrivate = false, isVirtual = false, 1240, 1080, "Lower")
        val hdmi = DisplayDescriptor(2, isValid = true, isPresentation = true, isPrivate = false, isVirtual = false, 1920, 1080, "HDMI")
        assertEquals(1, selectSecondaryDisplay(listOf(main, lower), hostDisplayId = 0)?.displayId)
        assertEquals(2, selectSecondaryDisplay(listOf(main, lower, hdmi), hostDisplayId = 0)?.displayId)
        assertNull(selectSecondaryDisplay(listOf(main, lower.copy(isVirtual = true)), hostDisplayId = 0))
        assertNull(selectSecondaryDisplay(listOf(main, lower.copy(isValid = false)), hostDisplayId = 0))
    }

    @Test fun externalDisplayActiveOnlyForDualScreenPlatformsWhenAutoAndConnected() {
        assertTrue(resolveExternalDisplayActive(GamePlatform.NDS, AppPreferences.EXTERNAL_DISPLAY_MODE_AUTO, true))
        assertTrue(resolveExternalDisplayActive(GamePlatform.N3DS, AppPreferences.EXTERNAL_DISPLAY_MODE_AUTO, true))
        assertFalse(resolveExternalDisplayActive(GamePlatform.NDS, AppPreferences.EXTERNAL_DISPLAY_MODE_OFF, true))
        assertFalse(resolveExternalDisplayActive(GamePlatform.N3DS, AppPreferences.EXTERNAL_DISPLAY_MODE_AUTO, false))
        assertFalse(resolveExternalDisplayActive(GamePlatform.GBA, AppPreferences.EXTERNAL_DISPLAY_MODE_AUTO, true))
        assertFalse(resolveExternalDisplayActive(GamePlatform.GAMECUBE, AppPreferences.EXTERNAL_DISPLAY_MODE_AUTO, true))
    }

    @Test fun companionDisplayActiveOnlyForSingleScreenConsolesWhenConnectedAndEnabled() {
        assertTrue(resolveCompanionDisplayActive(GamePlatform.GBA, AppPreferences.COMPANION_DISPLAY_MODE_DASHBOARD, true))
        assertTrue(resolveCompanionDisplayActive(GamePlatform.SNES, AppPreferences.COMPANION_DISPLAY_MODE_INFO, true))
        assertTrue(resolveCompanionDisplayActive(GamePlatform.N64, AppPreferences.COMPANION_DISPLAY_MODE_DASHBOARD, true))
        assertTrue(resolveCompanionDisplayActive(GamePlatform.GAMECUBE, AppPreferences.COMPANION_DISPLAY_MODE_INFO, true))
        assertTrue(resolveCompanionDisplayActive(GamePlatform.WII, AppPreferences.COMPANION_DISPLAY_MODE_DASHBOARD, true))
        assertFalse(resolveCompanionDisplayActive(GamePlatform.GBA, AppPreferences.COMPANION_DISPLAY_MODE_OFF, true))
        assertFalse(resolveCompanionDisplayActive(GamePlatform.SNES, AppPreferences.COMPANION_DISPLAY_MODE_DASHBOARD, false))
        assertFalse(resolveCompanionDisplayActive(GamePlatform.NDS, AppPreferences.COMPANION_DISPLAY_MODE_DASHBOARD, true))
        assertFalse(resolveCompanionDisplayActive(GamePlatform.N3DS, AppPreferences.COMPANION_DISPLAY_MODE_DASHBOARD, true))
    }

    @Test fun dualScreenSettingsTabVisibleOnlyWhenSecondaryDisplayConnected() {
        val singleScreenTabs = ConsoleSettingsPolicy.categories(ConsolePlatform.N3DS, hasSecondaryDisplay = false)
        assertFalse(SettingsCategory.DualScreen in singleScreenTabs)
        assertEquals(
            SettingsCategory.General,
            ConsoleSettingsPolicy.normalizeCategory(ConsolePlatform.N3DS, SettingsCategory.DualScreen, hasSecondaryDisplay = false)
        )

        val dualScreenTabs = ConsoleSettingsPolicy.categories(ConsolePlatform.N3DS, hasSecondaryDisplay = true)
        assertTrue(SettingsCategory.DualScreen in dualScreenTabs)
        assertEquals(
            SettingsCategory.DualScreen,
            ConsoleSettingsPolicy.normalizeCategory(ConsolePlatform.N3DS, SettingsCategory.DualScreen, hasSecondaryDisplay = true)
        )

        val dsDualTabs = ConsoleSettingsPolicy.categories(ConsolePlatform.NDS, hasSecondaryDisplay = true)
        assertTrue(SettingsCategory.DualScreen in dsDualTabs)
        assertFalse(SettingsCategory.DualScreen in ConsoleSettingsPolicy.categories(ConsolePlatform.GBA, hasSecondaryDisplay = false))
    }
}
