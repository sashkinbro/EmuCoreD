// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later


package com.sbro.emucored.ui.emulation

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.foundation.verticalScroll
import com.sbro.emucored.ui.common.AppAlertDialog as AlertDialog
import androidx.compose.material3.Text
import com.sbro.emucored.ui.theme.style.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import com.sbro.emucored.R
import com.sbro.emucored.core.RuntimeFailure
import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.ui.settings.rememberConsoleKeysPicker

private val MISSING_KEYS = mapOf(
    "wiiu_missing_disc_key" to ConsolePlatform.WIIU,
    "wiiu_missing_common_key" to ConsolePlatform.WIIU,
    "wii_missing_common_key" to ConsolePlatform.WII,
    "n3ds_missing_keys" to ConsolePlatform.N3DS
)

@Composable
internal fun RuntimeFailureDialog(failure: RuntimeFailure, onExit: () -> Unit, onRetry: (() -> Unit)? = null) {
    val addKeys = rememberConsoleKeysPicker(MISSING_KEYS[failure.detail]) { onRetry?.invoke() }
    AlertDialog(
        // A failed native device cannot resume by dismissing a dialog. Exit
        // uses the normal owned-session shutdown; it does not auto-save a fault.
        onDismissRequest = {},
        title = { Text(stringResource(
            if (failure.atLaunch) R.string.emulation_launch_failed else R.string.emulation_runtime_failure_title
        )) },
        text = {
            Column(Modifier.heightIn(max = 280.dp).verticalScroll(rememberScrollState())) {
                val hint = runtimeFailureHint(failure.detail)
                Text(stringResource(
                    hint ?: if (failure.atLaunch) R.string.emulation_launch_failure_description
                    else R.string.emulation_runtime_failure_description
                ))
                // The core's own words, for a report. A known reason is told in full above.
                if (hint == null) SelectionContainer {
                    Text(failure.detail, Modifier.testTag("runtime-failure-detail"))
                }
            }
        },
        dismissButton = if (failure.detail in MISSING_KEYS && onRetry != null) {
            { TextButton(onClick = addKeys) { Text(stringResource(R.string.wiiu_keys_add)) } }
        } else null,
        confirmButton = {
            TextButton(onClick = onExit, modifier = Modifier.testTag("runtime-failure-exit")) {
                Text(stringResource(R.string.emulation_exit))
            }
        }
    )
}
