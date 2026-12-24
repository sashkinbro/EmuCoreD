// SPDX-FileCopyrightText: 2026 SBRO
// SPDX-License-Identifier: LicenseRef-EmuCoreD-Proprietary
package com.sbro.emucored.core

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test
import java.util.concurrent.Callable
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

class SoftwareKeyboardTest {
    private val game = Executors.newSingleThreadExecutor()

    @After
    fun tearDown() {
        SoftwareKeyboard.cancelPending()
        game.shutdownNow()
    }

    private fun ask(initial: String) = game.submit(Callable {
        SoftwareKeyboard.execute(SoftwareKeyboard.KeyboardConfig().apply {
            initialText = initial
            rules = SoftwareKeyboard.AnyText
        })
    }).also {
        val until = System.nanoTime() + TimeUnit.SECONDS.toNanos(5)
        while (SoftwareKeyboard.request.value == null && System.nanoTime() < until) Thread.sleep(5)
    }

    /** The 3DS library is not loaded here, just as its core is not running in a Wii U game. */
    @Test
    fun aGameOfAnotherConsoleNeverAsksThe3dsCore() {
        val answer = ask("")
        val rules = SoftwareKeyboard.request.value!!.config.rules
        assertEquals(SoftwareKeyboard.ValidationError.None, rules.checkTyped("Ace"))
        assertEquals(SoftwareKeyboard.ValidationError.None, rules.checkFinal("Ace"))
        SoftwareKeyboard.submit("Ace", SoftwareKeyboard.BUTTON_SINGLE)
        assertEquals("Ace", answer.get(5, TimeUnit.SECONDS).text)
        assertNull(SoftwareKeyboard.request.value)
    }

    @Test
    fun dismissingKeepsWhatTheFieldHeld() {
        val answer = ask("Link")
        SoftwareKeyboard.cancelPending()
        assertEquals("Link", answer.get(5, TimeUnit.SECONDS).text)
    }
}
