package com.sbro.emucored.core.dolphin

import org.junit.Assert.assertEquals
import org.junit.Test

class GameCubeTriggersTest {
    private val sent = mutableListOf<String>()
    private val triggers = GameCubeTriggers { player, right, pull, click -> sent += "$player${if (right) "R" else "L"} $pull $click" }

    @Test fun aHalfPullDoesNotClickAndTheBottomDoes() {
        triggers.pull(0, true, 0.5f); triggers.trigger(0, true, true)
        triggers.pull(0, true, 0.95f)
        triggers.pull(0, true, 0.4f)
        triggers.pull(0, true, 0f); triggers.trigger(0, true, false)
        assertEquals(listOf("0R 0.5 false", "0R 0.95 true", "0R 0.4 false", "0R 0.0 false"), sent)
        sent.clear()
        // A key after that is a full press again.
        triggers.trigger(0, true, true)
        assertEquals(listOf("0R 1.0 true"), sent)
    }

    @Test fun buttonsAndKeysPullAllTheWay() {
        triggers.trigger(1, false, true); triggers.trigger(1, false, false)
        triggers.shoulder(2, true, true); triggers.shoulder(2, true, false)
        assertEquals(listOf("1L 1.0 true", "1L 0.0 false", "2R 1.0 true", "2R 0.0 false"), sent)
    }

    @Test fun aHeldShoulderIsNotLetGoByTheTrigger() {
        triggers.shoulder(0, false, true)
        triggers.pull(0, false, 0.3f); triggers.pull(0, false, 0f)
        assertEquals(listOf("0L 1.0 true"), sent)
        triggers.shoulder(0, false, false)
        assertEquals("0L 0.0 false", sent.last())
    }

    @Test fun badValuesAndUnknownPlayersAreIgnored() {
        triggers.pull(0, false, Float.NaN); triggers.trigger(7, true, true)
        assertEquals(emptyList<String>(), sent)
    }
}
