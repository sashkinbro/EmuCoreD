package com.sbro.emucored.data

import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Test

class PerGameScreenSwapTest {
    @Test fun swapRoundTripsForBothPlatformsWithoutAddingGraphicsOverrides() {
        for ((path, ds) in listOf("game.nds" to true, "game.3ds" to false)) {
            val original = PerGameSettings(gameKey = path, gameTitle = "Game", providedKeys = setOf("showFps"))
            val swapped = original.withScreenSwap(ds, true)
            val loaded = JSONObject(swapped.toJson().toString()).toPerGameSettings()
            assertTrue(loaded.resolveScreenSwap(ds, false))
            assertEquals(setOf("showFps", if (ds) "dsSwapScreens" else "swapScreens"), swapped.providedKeys)
            assertFalse(loaded.withScreenSwap(ds, false).resolveScreenSwap(ds, true))
            assertNull(original.swapScreens)
            assertNull(original.dsSwapScreens)
        }
    }

    @Test fun oldProfilesRetainTheirLegacySwapAndExplicitChoiceWins() {
        val old = PerGameSettings(gameKey = "game.3ds", gameTitle = "Game", coreOptions = mapOf("swap_screen" to "true"))
        assertTrue(old.resolveScreenSwap(false, false))
        assertFalse(old.withScreenSwap(false, false).resolveScreenSwap(false, true))
        assertNull(old.withScreenSwap(false, false).providedKeys)
        assertTrue(PerGameSettings(gameKey = "other.nds", gameTitle = "Other").resolveScreenSwap(true, true))
    }

    /** The old "swapped" put the DS screens in the order of the console, which is the plain order now. */
    @Test fun oldSwapOfADsGameLeavesTheTouchscreenBelow() {
        for (saved in listOf(true, false)) {
            val old = JSONObject("""{"gameKey":"game.nds","gameTitle":"Game","swapScreens":$saved}""").toPerGameSettings()
            assertFalse(old.resolveScreenSwap(true, false))
        }
    }
}
