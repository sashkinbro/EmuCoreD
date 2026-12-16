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
