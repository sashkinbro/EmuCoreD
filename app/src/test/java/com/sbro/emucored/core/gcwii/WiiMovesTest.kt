package com.sbro.emucored.core.gcwii

import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.platform.session.ConsolePadState
import com.sbro.emucored.core.platform.session.EngineButton
import com.sbro.emucored.core.platform.session.PAD_ALL_RELEASED
import com.sbro.emucored.data.CustomTouchControl
import com.sbro.emucored.data.PadKeys
import com.sbro.emucored.ui.common.ConsoleOverlayPolicy
import org.junit.Assert.*
import org.junit.Test

class WiiMovesTest {
    @Test fun oppositeSwingsMeetInTheMiddleAndAReleaseGivesTheOtherBack() {
        val moves = WiiMoves()
        assertEquals(WiiMove.SWING_X, moves.press(EngineButton.SWING_LEFT, true))
        assertEquals(-1f, moves.at(WiiMove.SWING_X), 0f)
        moves.press(EngineButton.SWING_RIGHT, true)
        assertEquals(0f, moves.at(WiiMove.SWING_X), 0f)
        moves.press(EngineButton.SWING_LEFT, false)
        assertEquals(1f, moves.at(WiiMove.SWING_X), 0f)
        assertEquals("up and down are another axis", 0f, moves.at(WiiMove.SWING_Y), 0f)
    }

    @Test fun aTiltButtonAddsToTheStickAndNeverGoesPastTheEnd() {
        val moves = WiiMoves()
        moves.tilt(0.4f, -0.5f)
        moves.press(EngineButton.TILT_RIGHT, true)
        moves.press(EngineButton.TILT_FORWARD, true)
        assertEquals(1f, moves.at(WiiMove.TILT_X), 0f)
        assertEquals(0.5f, moves.at(WiiMove.TILT_Y), 0.001f)
        moves.press(EngineButton.TILT_RIGHT, false)
        assertEquals("the stick is where it was", 0.4f, moves.at(WiiMove.TILT_X), 0.001f)
        moves.reset()
        assertEquals(0f, moves.at(WiiMove.TILT_Y), 0f)
    }

    /** From the key of the app to the button of the engine, through the bit both sides agree on. */
    @Test fun everyMoveHasAKeyABitAndAButton() {
        val pad = ConsolePadState()
        for ((index, id) in PadKeys.WII_MOVES.withIndex()) {
            assertEquals(132 + index, PadKeys.wiiMove(id))
            val seen = mutableListOf<Pair<EngineButton, Boolean>>()
            pad.update(0, PAD_ALL_RELEASED and (1 shl (19 + index)).inv(), true) { _, button, pressed -> seen += button to pressed }
            pad.update(0, PAD_ALL_RELEASED, true) { _, button, pressed -> seen += button to pressed }
            val button = EngineButton.valueOf(id.uppercase())
            assertEquals(listOf(button to true, button to false), seen)
            assertNotNull(id, WiiMove.of(button))
            assertTrue(id, id in CustomTouchControl.ALLOWED_ACTION_IDS)
        }
        assertNull(PadKeys.wiiMove("a"))
        assertNull(WiiMove.of(EngineButton.A))
    }

    @Test fun onlyAWiiRemoteCanBeMoved() {
        fun moves(platform: ConsolePlatform, profile: String = "nunchuk") =
            PadKeys.WII_MOVES.filter(ConsoleOverlayPolicy.forPlatform(platform, profile)::supportsAction)
        assertEquals(PadKeys.WII_MOVES, moves(ConsolePlatform.WII))
        assertEquals("no Nunchuk to shake", PadKeys.WII_MOVES - "nunchuk_shake", moves(ConsolePlatform.WII, "sideways"))
        assertTrue(moves(ConsolePlatform.WII, "classic").isEmpty())
        assertTrue(moves(ConsolePlatform.WII, "gamecube").isEmpty())
        for (platform in ConsolePlatform.entries - ConsolePlatform.WII) assertTrue(platform.name, moves(platform).isEmpty())
    }

    @Test fun everyMoveHasItsOwnSymbol() {
        val policy = ConsoleOverlayPolicy.forPlatform(ConsolePlatform.WII)
        val symbols = PadKeys.WII_MOVES.map { requireNotNull(policy.buttonLabel(it)) }
        assertEquals(symbols.size, symbols.toSet().size)
    }
}
