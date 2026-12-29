// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: LicenseRef-EmuCoreD-Proprietary
package com.sbro.emucored.ui.emulation

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Face
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import com.sbro.emucored.R
import com.sbro.emucored.core.MiiSelector
import com.sbro.emucored.ui.common.AppAlertDialog
import com.sbro.emucored.ui.theme.neon.neonShape
import com.sbro.emucored.ui.theme.style.Button
import com.sbro.emucored.ui.theme.style.OutlinedButton
import com.sbro.emucored.ui.theme.style.TextButton

@Composable
fun MiiSelectorDialog(request: MiiSelector.Request) {
    val config = request.config
    val standard = stringResource(R.string.mii_selector_standard)
    val names = remember(request, standard) { listOf(standard) + config.miiNames }
    // The game counts only the user's own Mii; the list here starts with the standard one.
    val preferred = remember(request) {
        (config.initiallySelectedMiiIndex + 1).takeIf { it in 1..config.miiNames.size.toLong() }?.toInt() ?: 1
    }
    val listState = rememberLazyListState(initialFirstVisibleItemIndex = preferred)
    val focusRequester = remember { FocusRequester() }

    AppAlertDialog(
        onDismissRequest = { MiiSelector.dismiss() },
        icon = {
            Icon(
                imageVector = Icons.Rounded.Face,
                contentDescription = null,
                tint = MaterialTheme.colorScheme.primary
            )
        },
        title = { Text(config.title.ifBlank { stringResource(R.string.mii_selector_title) }) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                Text(stringResource(R.string.mii_selector_message))
                LazyColumn(
                    state = listState,
                    modifier = Modifier.heightIn(max = 220.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    items(names.size) { index ->
                        val choose = { MiiSelector.choose(index) }
                        if (index == preferred) {
                            Button(
                                onClick = choose,
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .focusRequester(focusRequester),
                                shape = neonShape(14.dp)
                            ) { Text(names[index]) }
                        } else {
                            OutlinedButton(
                                onClick = choose,
                                modifier = Modifier.fillMaxWidth(),
                                shape = neonShape(14.dp)
                            ) { Text(names[index]) }
                        }
                    }
                }
            }
        },
        confirmButton = {
            if (config.enableCancelButton) {
                TextButton(onClick = { MiiSelector.dismiss() }) {
                    Text(stringResource(R.string.software_keyboard_cancel))
                }
            }
        }
    )

    LaunchedEffect(request) { val _ = runCatching { focusRequester.requestFocus() } }
}
