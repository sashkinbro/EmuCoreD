// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.DelicateCoroutinesApi
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.GlobalScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.job
import kotlinx.coroutines.launch

/** Runs [close] once a cancelled scope has really stopped: a query that blocks goes on until its end. */
@OptIn(DelicateCoroutinesApi::class)
internal fun CoroutineScope.afterWork(close: () -> Unit): Job {
    val work = coroutineContext.job
    return GlobalScope.launch(Dispatchers.IO) {
        work.join()
        close()
    }
}
