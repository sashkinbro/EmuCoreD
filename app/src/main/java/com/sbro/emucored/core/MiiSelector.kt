// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: LicenseRef-EmuCoreD-Proprietary
package com.sbro.emucored.core

import androidx.annotation.Keep
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.runBlocking

/**
 * Emulated Mii selector applet. A game asks which Mii plays and does not go on until it has one:
 * told "cancelled", many simply ask again, for ever. So with no Mii of the user's own the standard
 * one is taken without a question, and only with a real choice the user is asked.
 */
@Keep
object MiiSelector {
    @Keep
    class MiiSelectorConfig {
        @JvmField
        var enableCancelButton: Boolean = true
        @JvmField
        var title: String = ""
        @JvmField
        var initiallySelectedMiiIndex: Long = 0L
        @JvmField
        var miiNames: Array<String> = emptyArray()
    }

    @Keep
    class MiiSelectorData {
        @JvmField
        var returnCode: Long = 0L
        @JvmField
        var index: Int = 0
    }

    /** Entry 0 is the standard Mii; the user's own follow from 1. */
    data class Request(
        val config: MiiSelectorConfig,
        val result: CompletableDeferred<MiiSelectorData>
    )

    private const val CHOSEN = 0L
    private const val CANCELLED = 1L

    private val _request = MutableStateFlow<Request?>(null)
    val request: StateFlow<Request?> = _request.asStateFlow()

    /** Only one game runs, so a request still open belongs to a game that is gone. */
    @JvmStatic
    fun execute(config: MiiSelectorConfig): MiiSelectorData {
        if (config.miiNames.isEmpty()) return answer(0)
        dismiss()
        val result = CompletableDeferred<MiiSelectorData>()
        _request.value = Request(config, result)
        return runBlocking { result.await() }
    }

    fun choose(index: Int) = complete { answer(index) }

    /** The user walked away. A game that does not allow that gets the standard Mii. */
    fun dismiss() = complete { config ->
        if (config.enableCancelButton) MiiSelectorData().also { it.returnCode = CANCELLED } else answer(0)
    }

    private fun answer(index: Int) = MiiSelectorData().also {
        it.returnCode = CHOSEN
        it.index = index
    }

    private inline fun complete(result: (MiiSelectorConfig) -> MiiSelectorData) {
        val pending = _request.value ?: return
        if (_request.compareAndSet(pending, null)) pending.result.complete(result(pending.config))
    }
}
