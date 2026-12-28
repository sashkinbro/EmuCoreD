package com.sbro.emucored.data

import com.sbro.emucored.core.platform.ConsolePlatform
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** EmuCoreD runs many consoles: the remap table must offer only what each one has, by its own names. */
@org.junit.runner.RunWith(org.robolectric.RobolectricTestRunner::class)
@org.robolectric.annotation.Config(manifest = org.robolectric.annotation.Config.NONE, sdk = [35])
class InputRemapConsoleTest {
    @Test fun gameProfileWinsOverConsoleWhichWinsOverGlobal() {
        val global = InputRemapProfile(swapConfirm = true)
        val gameCube = InputRemapProfile(turboKeys = setOf(PadKeys.A))
        val game = InputRemapProfile(swapShoulders = true)
        val store = InputRemapStore(
            global = global,
            consoles = mapOf(ConsolePlatform.GAMECUBE.id to gameCube),
            games = mapOf("/games/mario.rvz" to game)
        )
        assertEquals(game, store.forGame("/games/mario.rvz", ConsolePlatform.GAMECUBE.id))
        assertEquals(gameCube, store.forGame("/games/other.rvz", ConsolePlatform.GAMECUBE.id))
        assertEquals(global, store.forGame("/games/zelda.z64", ConsolePlatform.N64.id))
        assertEquals(global, store.forConsole(null))
    }

    @Test fun eachConsoleOffersOnlyItsOwnButtons() {
        val gameCube = PadKeys.buttonsFor(ConsolePlatform.GAMECUBE)
        assertTrue(PadKeys.SELECT in gameCube) // the GameCube Z button
        assertFalse(PadKeys.ZL in gameCube)
        assertEquals("Z", PadKeys.label(PadKeys.SELECT, ConsolePlatform.GAMECUBE))

        val n3ds = PadKeys.buttonsFor(ConsolePlatform.N3DS)
        assertTrue(listOf(PadKeys.ZL, PadKeys.ZR, PadKeys.START, PadKeys.SELECT).all { it in n3ds })

        val gameBoy = PadKeys.buttonsFor(ConsolePlatform.GB)
        assertEquals(setOf(PadKeys.A, PadKeys.B, PadKeys.START, PadKeys.SELECT) + PadKeys.DPAD, gameBoy.toSet())
        assertTrue(PadKeys.sticksFor(ConsolePlatform.NDS).isEmpty())
        assertEquals(8, PadKeys.sticksFor(ConsolePlatform.GAMECUBE).size)
    }

    @Test fun theStickDrivesTheDpadOfAConsoleWithoutOne() {
        val withoutStick = setOf(ConsolePlatform.NDS, ConsolePlatform.GBA, ConsolePlatform.GB, ConsolePlatform.GBC,
            ConsolePlatform.NES, ConsolePlatform.SNES, ConsolePlatform.VB)
        // The worst global profile for such a console: it would leave its D-pad without any input.
        val store = InputRemapStore(global = InputRemapProfile(dpadAsLeftStick = true, swapSticks = true))
        ConsolePlatform.entries.forEach { console ->
            val map = com.sbro.emucored.core.InputRemapper.buildKeyMap(store.inGame(null, console.id))
            val stick = PadKeys.LEFT_STICK.map { map[it] ?: it }
            val dpad = PadKeys.DPAD.map { map[it] ?: it }
            if (console in withoutStick) {
                assertEquals(console.id, PadKeys.DPAD, stick)
                assertEquals(console.id, PadKeys.DPAD, dpad)
                assertEquals(console.id, PadKeys.RIGHT_STICK, PadKeys.RIGHT_STICK.map { map[it] ?: it })
            } else {
                assertEquals(console.id, PadKeys.RIGHT_STICK, stick)
                assertEquals(console.id, PadKeys.LEFT_STICK, dpad)
            }
        }
        assertEquals(store.global, store.inGame(null, null))
    }

    @Test fun aRebuiltStickDirectionKeepsItsOwnButton() {
        val own = InputRemapProfile(buttonRemap = mapOf(PadKeys.LEFT_STICK_UP to PadKeys.A))
        val map = com.sbro.emucored.core.InputRemapper.buildKeyMap(InputRemapStore(global = own).inGame(null, "nes"))
        assertEquals(PadKeys.A, map[PadKeys.LEFT_STICK_UP])
        assertEquals(PadKeys.DOWN, map[PadKeys.LEFT_STICK_DOWN])
    }

    @Test fun n64ShowsItsOwnButtonNames() {
        assertEquals("Z", PadKeys.label(PadKeys.ZL, ConsolePlatform.N64))
        assertEquals("C↑", PadKeys.label(PadKeys.RIGHT_STICK_UP, ConsolePlatform.N64))
        assertEquals("ZL", PadKeys.label(PadKeys.ZL, ConsolePlatform.N3DS))
    }

    @Test fun unknownConsolesAreDroppedFromABackup() = kotlinx.coroutines.runBlocking {
        val context = org.robolectric.RuntimeEnvironment.getApplication()
        val repository = InputRemapRepository(context)
        val json = org.json.JSONObject().put(
            "consoles",
            org.json.JSONObject()
                .put("gamecube", org.json.JSONObject().put("swapConfirm", true))
                .put("ps2", org.json.JSONObject().put("swapConfirm", true))
        )
        repository.importJson(json)
        assertEquals(setOf("gamecube"), repository.read().consoles.keys)
    }
}
