// SPDX-FileCopyrightText: 2026 SBRO
// SPDX-License-Identifier: LicenseRef-EmuCoreD-Proprietary
package com.sbro.emucored.core

import java.util.concurrent.CompletableFuture
import java.util.concurrent.TimeUnit
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class MiiSelectorTest {
    private fun config(cancel: Boolean, vararg names: String) = MiiSelector.MiiSelectorConfig().apply {
        enableCancelButton = cancel
        miiNames = arrayOf(*names)
    }

    /** Asks as the game's thread does and answers once the request is up. */
    private fun ask(config: MiiSelector.MiiSelectorConfig, answer: () -> Unit): MiiSelector.MiiSelectorData {
        val asked = CompletableFuture.supplyAsync { MiiSelector.execute(config) }
        val end = System.nanoTime() + TimeUnit.SECONDS.toNanos(5)
        while (MiiSelector.request.value?.config !== config && System.nanoTime() < end) Thread.sleep(2)
        answer()
        return asked.get(5, TimeUnit.SECONDS)
    }

    @Test
    fun `without own Mii the game gets the standard one, not a refusal`() {
        val data = MiiSelector.execute(config(cancel = true))
        assertEquals(0L, data.returnCode)
        assertEquals(0, data.index)
        assertNull(MiiSelector.request.value)
    }

    @Test
    fun `the chosen Mii is handed over`() {
        val data = ask(config(cancel = true, "A", "B")) { MiiSelector.choose(2) }
        assertEquals(0L, data.returnCode)
        assertEquals(2, data.index)
        assertNull(MiiSelector.request.value)
    }

    @Test
    fun `leaving the question cancels only where the game allows it`() {
        assertEquals(1L, ask(config(cancel = true, "A")) { MiiSelector.dismiss() }.returnCode)
        assertEquals(0L, ask(config(cancel = false, "A")) { MiiSelector.dismiss() }.returnCode)
    }
}
