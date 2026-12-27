// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common

import kotlinx.coroutines.plus
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.CoroutineScope
import com.sbro.emucored.EmuCoreDApp
import androidx.compose.ui.platform.LocalContext
import androidx.compose.runtime.Composable
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember

/**
 * Like [remember], but the value also survives the composable leaving and
 * re-entering the composition. Lazy list items are disposed when they scroll
 * out of view, which would otherwise reset their state, re-run their loaders
 * and replay their entrance animations on every scroll back.
 *
 * The value lives in a process-wide store under [key]; every caller must use a
 * unique, stable key and keep the value type consistent for that key.
 */
@Composable
fun <T> rememberRetainedState(key: String, initialValue: T): MutableState<T> =
    remember { RetainedStateStore.get(key, initialValue) }

/** For downloads that must be finished also when the user leaves the screen or scrolls their card away. */
@Composable
internal fun rememberInstallScope(): CoroutineScope {
    val context = LocalContext.current.applicationContext
    return remember(context) { (context as EmuCoreDApp).applicationScope + Dispatchers.Main.immediate }
}

private object RetainedStateStore {
    private val states = HashMap<String, MutableState<*>>()

    @Suppress("UNCHECKED_CAST")
    fun <T> get(key: String, initialValue: T): MutableState<T> =
        states.getOrPut(key) { mutableStateOf(initialValue) } as MutableState<T>
}
