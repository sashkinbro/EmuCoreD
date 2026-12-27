package com.sbro.emucored.ui.common

import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.data.CustomTouchControl
import org.junit.Assert.*
import org.junit.Test

class ConsoleOverlayPolicyTest {
    @Test fun digitalConsolesExposeOnlyTheirOwnButtonsAndNoAnalogOrTouch() {
        val basic = setOf("a", "b", "select", "start", "dpad_up", "dpad_down", "dpad_left", "dpad_right")
        for (platform in listOf(ConsolePlatform.GB, ConsolePlatform.GBC, ConsolePlatform.NES, ConsolePlatform.GBA, ConsolePlatform.SNES)) {
            val policy = ConsoleOverlayPolicy.forPlatform(platform)
            val expected = basic + when (platform) {
                ConsolePlatform.GBA -> setOf("l", "r")
                ConsolePlatform.SNES -> setOf("x", "y", "l", "r")
                else -> emptySet()
            }
            val candidates = basic + setOf("x", "y", "l", "r", "zl", "zr", "home", "touch", "swap_screen")
            assertEquals(platform.name, expected, candidates.filter(policy::supportsAction).toSet())
            assertFalse(policy.leftAnalog)
            assertFalse(policy.rightAnalog)
            assertFalse(policy.guestTouch)
        }
    }

    @Test fun virtualBoyHasASecondDpadWhereOthersHaveAStick() {
        val policy = ConsoleOverlayPolicy.forPlatform(ConsolePlatform.VB)
        val all = listOf("a", "b", "x", "y", "select", "start", "l", "r", "zl", "zr", "home", "touch", "dpad_up")
        assertEquals(setOf("a", "b", "select", "start", "l", "r", "dpad_up"), all.filter(policy::supportsAction).toSet())
        assertFalse(policy.leftAnalog || policy.rightAnalog || policy.guestTouch)
        assertTrue(policy.rightDpad && policy.rightButtons)
        assertTrue(policy.supportsControl("right_stick"))
        assertFalse(policy.supportsControl("left_stick"))
        for (platform in ConsolePlatform.entries - ConsolePlatform.VB) {
            val other = ConsoleOverlayPolicy.forPlatform(platform)
            assertFalse(platform.name, other.rightDpad)
            assertEquals(platform.name, platform == ConsolePlatform.N64, other.rightButtons)
        }
    }

    @Test fun gameCubeUsesSelectTransportForZAndDoesNotDuplicateTriggers() {
        val policy = ConsoleOverlayPolicy.forPlatform(ConsolePlatform.GAMECUBE)
        assertEquals("Z", policy.buttonLabel("select"))
        assertEquals("select", policy.inputAlias("z"))
        assertTrue(policy.supportsAction("z"))
        assertFalse(policy.supportsControl("zl"))
        assertFalse(policy.supportsControl("zr"))
        assertFalse(policy.isShake("zr"))
        assertFalse(policy.guestTouch)
        assertTrue(policy.leftAnalog && policy.rightAnalog)
    }

    @Test fun everyN64CButtonHasASlotAndAName() {
        val policy = ConsoleOverlayPolicy.forPlatform(ConsolePlatform.N64)
        val slots = mapOf("x" to "C↑", "y" to "C↓", "select" to "C←", "zr" to "C→")
        for ((id, label) in slots) {
            assertTrue(id, policy.supportsAction(id))
            assertEquals(label, policy.buttonLabel(id))
        }
    }

    @Test fun wiiProfilesHaveCorrectButtonsLabelsAndAnalogDevices() {
        val remote = ConsoleOverlayPolicy.forPlatform(ConsolePlatform.WII, "remote")
        assertEquals("1", remote.buttonLabel("x"))
        assertEquals("2", remote.buttonLabel("y"))
        assertEquals("+", remote.buttonLabel("start"))
        assertEquals("−", remote.buttonLabel("select"))
        assertFalse(remote.leftAnalog)
        assertTrue(remote.rightAnalog)
        assertFalse(remote.supportsAction("l"))
        assertTrue(remote.supportsAction("zr") && remote.isShake("zr"))
        assertFalse(remote.supportsAction("zl"))
        assertEquals(remote, ConsoleOverlayPolicy.forPlatform(ConsolePlatform.WII, "sideways"))
        val nunchuk = ConsoleOverlayPolicy.forPlatform(ConsolePlatform.WII, "nunchuk")
        assertEquals("C", nunchuk.buttonLabel("l"))
        assertEquals("Z", nunchuk.buttonLabel("r"))
        assertTrue(nunchuk.leftAnalog && nunchuk.rightAnalog)
        assertFalse(nunchuk.supportsAction("zl"))
        val classic = ConsoleOverlayPolicy.forPlatform(ConsolePlatform.WII, "classic")
        assertNull(classic.buttonLabel("x"))
        assertTrue(classic.supportsAction("zl"))
        assertTrue(classic.supportsAction("zr"))
        assertFalse(classic.guestTouch)
        assertFalse(classic.isShake("zr"))
        assertEquals(nunchuk, ConsoleOverlayPolicy.forPlatform(ConsolePlatform.WII, "invalid"))
    }

    @Test fun aWiiGameWithAGameCubeControllerHasThatConsolesButtons() {
        val wii = ConsoleOverlayPolicy.forPlatform(ConsolePlatform.WII, "gamecube")
        val cube = ConsoleOverlayPolicy.forPlatform(ConsolePlatform.GAMECUBE)
        for (id in listOf("a", "b", "x", "y", "l", "r", "zl", "zr", "z", "c", "one", "two", "plus", "minus", "start", "select",
            "dpad_up", "left_stick", "right_stick", "dpad_cluster")) {
            assertEquals(id, cube.supportsControl(id), wii.supportsControl(id))
            assertEquals(id, cube.buttonLabel(id), wii.buttonLabel(id))
            assertEquals(id, cube.inputAlias(id), wii.inputAlias(id))
        }
        assertFalse(wii.isShake("zr"))
        // No remote is connected then, so there is nothing to point with and no HOME button.
        assertFalse(wii.guestTouch || wii.supportsAction("home"))
    }

    @Test fun runtimeCustomButtonFilteringNeverMutatesStoredLayouts() {
        val original = listOf(CustomTouchControl(id = "valid", actionId = "a", secondaryActionId = "x", widthDp = 88),
            CustomTouchControl(id = "unsupported", actionId = "x"))
        val filtered = ConsoleOverlayPolicy.forPlatform(ConsolePlatform.GB).customControls(original)
        assertEquals(1, filtered.size)
        assertEquals("valid", filtered.single().id)
        assertEquals(88, filtered.single().widthDp)
        assertNull(filtered.single().secondaryActionId)
        assertEquals("x", original.first().secondaryActionId)
        assertEquals(2, original.size)
    }

    @Test fun dsAndThreeDsKeepEstablishedButtonsAndTouch() {
        val ds = ConsoleOverlayPolicy.forPlatform(ConsolePlatform.NDS)
        assertTrue(ds.guestTouch)
        assertFalse(ds.leftAnalog || ds.rightAnalog)
        assertTrue(ds.supportsAction("swap_screen"))
        assertFalse(ds.supportsAction("home"))
        assertTrue(ds.supportsAction("zr") && ds.isBlow("zr"))
        assertFalse(ds.supportsAction("zl"))
        assertFalse(ConsoleOverlayPolicy.forPlatform(ConsolePlatform.N3DS).isBlow("zr"))
        assertTrue(ConsolePlatform.entries.all { ConsoleOverlayPolicy.forPlatform(it).supportsAction("fast_forward") })
        val threeDs = ConsoleOverlayPolicy.forPlatform(ConsolePlatform.N3DS)
        assertTrue(threeDs.leftAnalog && threeDs.rightAnalog && threeDs.guestTouch)
        for (id in listOf("zl", "zr", "home", "touch", "left_input_toggle")) assertTrue(threeDs.supportsControl(id))
    }

    @Test fun aWiiUPlayerHasTheButtonsOfTheChosenController() {
        val all = listOf("a", "b", "x", "y", "l", "r", "zl", "zr", "start", "select", "home", "l3", "r3", "mic")
        fun buttons(controller: String?) = ConsoleOverlayPolicy.forPlatform(ConsolePlatform.WIIU, controller).let { p -> all.filter(p::supportsAction).toSet() }
        assertEquals(all.toSet(), buttons(null))
        assertEquals(all.toSet(), buttons("gamepad"))
        assertEquals(all.toSet() - "mic", buttons("pro"))
        val remote = setOf("a", "b", "x", "y", "zr", "start", "select", "home")
        assertEquals(remote, buttons("remote"))
        assertEquals(remote, buttons("sideways"))
        assertEquals(remote + setOf("l", "r"), buttons("nunchuk"))
        val held = ConsoleOverlayPolicy.forPlatform(ConsolePlatform.WIIU, "nunchuk")
        assertEquals(listOf("A", "B", "1", "2", "C", "Z"), listOf("a", "b", "x", "y", "l", "r").map(held::buttonLabel))
        assertTrue(held.isShake("zr") && held.leftAnalog && held.rightAnalog && held.guestTouch)
        assertEquals(listOf("2", "1"), listOf("a", "b").map(ConsoleOverlayPolicy.forPlatform(ConsolePlatform.WIIU, "sideways")::buttonLabel))
        assertNull(ConsoleOverlayPolicy.forPlatform(ConsolePlatform.WIIU).buttonLabel("a"))
        assertEquals("controller", ConsoleOverlayPolicy.controllerOption(ConsolePlatform.WIIU))
        assertEquals("wii_profile", ConsoleOverlayPolicy.controllerOption(ConsolePlatform.WII))
    }
}
