// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.util.concurrent.CountDownLatch
import java.util.concurrent.atomic.AtomicBoolean

class AfterWorkTest {
    @Test fun theDatabaseIsClosedOnlyWhenTheBlockingQueryIsOver() = runBlocking {
        val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        val started = CountDownLatch(1)
        val goOn = CountDownLatch(1)
        val closed = AtomicBoolean()
        val closedDuringQuery = AtomicBoolean()
        scope.launch {
            started.countDown()
            goOn.await()
            closedDuringQuery.set(closed.get())
        }
        started.await()
        scope.cancel()
        val close = scope.afterWork { closed.set(true) }
        Thread.sleep(50)
        assertFalse(closed.get())
        goOn.countDown()
        close.join()
        assertTrue(closed.get())
        assertFalse(closedDuringQuery.get())
    }
}
