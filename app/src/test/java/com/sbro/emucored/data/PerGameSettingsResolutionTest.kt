package com.sbro.emucored.data

import org.junit.Assert.*
import org.junit.Test

class PerGameSettingsResolutionTest {
    @Test fun managerEditRetainsExplicitSwapWithoutAddingUnrelatedOverrides() {
        for ((path, ds) in listOf("game.nds" to true, "game.3ds" to false)) {
            for (swapped in listOf(false, true)) {
                val defaults = PerGameSettings(gameKey = path, gameTitle = "Game", renderer = 14)
                val saved = defaults.copy(providedKeys = emptySet()).withScreenSwap(ds, swapped)
                val managerEdited = saved.resolveAgainst(defaults).copy(showFps = true, providedKeys = null)
                val reloaded = managerEdited.toJson().toPerGameSettings()
                assertEquals(swapped, if (ds) reloaded.dsSwapScreens else reloaded.swapScreens)
                assertEquals(swapped, reloaded.resolveScreenSwap(ds, !swapped))
                assertEquals(14, reloaded.renderer)
            }
        }
    }

    @Test fun gamepadButtonsShaderAndButtonLookSurviveTheManager() {
        val defaults = PerGameSettings(gameKey = "game.3ds", gameTitle = "Game")
        val bindings = mapOf(0 to mapOf("l2" to 104, "r2" to 105))
        val stored = defaults.copy(
            gamepadBindingsByPad = bindings,
            shaderChainOverrideEnabled = true,
            shaderChainPreset = "crt.slangp",
            touchControlVisualStyle = TouchControlVisualStyle.entries.last(),
            touchControlPressEffect = TouchControlPressEffect.entries.last(),
            touchControlsLayout = TouchControlsLayoutProfile(stickScale = 120)
        ).toJson().toPerGameSettings()
        val savedAgain = stored.resolveAgainst(defaults).copy(showFps = true, providedKeys = null)
            .toJson().toPerGameSettings()
        assertTrue(savedAgain.showFps)
        assertEquals(bindings, savedAgain.gamepadBindingsByPad)
        assertEquals(true, savedAgain.shaderChainOverrideEnabled)
        assertEquals("crt.slangp", savedAgain.shaderChainPreset)
        assertEquals(stored.touchControlVisualStyle, savedAgain.touchControlVisualStyle)
        assertEquals(stored.touchControlPressEffect, savedAgain.touchControlPressEffect)
        assertEquals(120, savedAgain.touchControlsLayout?.stickScale)
    }

    @Test fun aGameKeepsOnlyButtonsOfItsOwnAndAlsoClearedOnes() {
        val common = mapOf(0 to mapOf("zl" to 104))
        assertFalse(hasOwnGamepadBindings(common, common))
        assertFalse(hasOwnGamepadBindings(mapOf(0 to emptyMap()), emptyMap()))
        assertTrue(hasOwnGamepadBindings(common + (1 to mapOf("a" to 96)), common))
        assertTrue(hasOwnGamepadBindings(emptyMap(), common))
        val cleared = PerGameSettings(gameKey = "game.rvz", gameTitle = "Game", providedKeys = setOf("gamepadBindingsByPad"))
            .toJson().toPerGameSettings()
        val resolved = cleared.resolveAgainst(PerGameSettings(gameKey = "game.rvz", gameTitle = "Game", gamepadBindingsByPad = common))
        assertEquals(emptyMap<Int, Map<String, Int>>(), resolved.gamepadBindingsByPad)
    }

    /** A field left out there reads as the default, and the next change of any other setting erases it. */
    @Test fun everyFieldOfAProfileIsReadBack() {
        val names = PerGameSettings::class.java.declaredFields
            .filterNot { it.isSynthetic || java.lang.reflect.Modifier.isStatic(it.modifiers) }.map { it.name }
        val source = java.io.File("src/main/java/com/sbro/emucored/data/PerGameSettingsResolution.kt").readText()
        // The repository stamps the time itself on every save.
        assertEquals(emptyList<String>(), names.filter { it != "updatedAt" && !Regex("\\b$it = ").containsMatchIn(source) })
    }

    @Test fun managerEditRetainsLegacySwapAndKeepsMissingChoiceInherited() {
        val defaults = PerGameSettings(gameKey = "game.3ds", gameTitle = "Game")
        val legacy = defaults.copy(coreOptions = mapOf("swap_screen" to "true"), providedKeys = setOf("coreOptions"))
        assertTrue(legacy.resolveAgainst(defaults).copy(showFps = true).resolveScreenSwap(ds = false, fallback = false))
        assertNull(defaults.copy(providedKeys = emptySet()).resolveAgainst(defaults).swapScreens)
    }
}
