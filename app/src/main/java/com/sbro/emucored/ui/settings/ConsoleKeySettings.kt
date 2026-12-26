// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.settings

import android.net.Uri
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.Key
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import com.sbro.emucored.R
import com.sbro.emucored.core.keys.ConsoleKeyFiles
import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.ui.common.AppAlertDialog
import com.sbro.emucored.ui.common.safeLaunch
import com.sbro.emucored.ui.common.showNoDocumentPickerMessage
import com.sbro.emucored.ui.theme.style.TextButton
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** The consoles whose encrypted games open only with the user's own keys. */
internal val keyConsoles = listOf(ConsolePlatform.N3DS, ConsolePlatform.WII, ConsolePlatform.WIIU)

/**
 * Lets the user choose a key file; the app finds out itself which console it is for. [onAdded] runs once there is
 * something in it for [platform], or for any console when that is null. Returns what opens the chooser.
 */
@Composable
internal fun rememberConsoleKeysPicker(platform: ConsolePlatform?, onAdded: () -> Unit): () -> Unit {
    val context = LocalContext.current
    val app = context.applicationContext
    val scope = rememberCoroutineScope()
    val wanted by rememberUpdatedState(platform)
    val added by rememberUpdatedState(onAdded)
    val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        if (uri != null) scope.launch {
            val consoles = withContext(Dispatchers.IO) { runCatching { ConsoleKeyFiles(app).import(uri) }.getOrDefault(emptySet()) }
            if (if (wanted == null) consoles.isEmpty() else wanted !in consoles) {
                Toast.makeText(app, R.string.console_keys_invalid, Toast.LENGTH_LONG).show()
            } else added()
        }
    }
    // Some file managers call a .txt or a .bin something else, so every file can be chosen; its content decides.
    return { picker.safeLaunch(arrayOf("*/*")) { context.showNoDocumentPickerMessage() } }
}

/** Which consoles have keys, and what reads it anew. */
@Composable
internal fun rememberConsoleKeyStates(): Pair<Map<ConsolePlatform, ConsoleKeyFiles.State>, () -> Unit> {
    val context = LocalContext.current.applicationContext
    var states by remember { mutableStateOf(emptyMap<ConsolePlatform, ConsoleKeyFiles.State>()) }
    var changes by remember { mutableIntStateOf(0) }
    LaunchedEffect(context, changes) {
        states = withContext(Dispatchers.IO) { ConsoleKeyFiles(context).let { files -> keyConsoles.associateWith(files::state) } }
    }
    return states to { changes++ }
}

@Composable
internal fun RemoveKeysItem(title: String, onRemove: suspend () -> Unit) {
    val scope = rememberCoroutineScope()
    var confirm by remember { mutableStateOf(false) }
    SettingsItem(icon = Icons.Rounded.DeleteOutline, label = title, value = "", onClick = { confirm = true })
    if (confirm) AppAlertDialog(
        onDismissRequest = { confirm = false },
        title = { Text(title) },
        confirmButton = {
            TextButton(onClick = {
                confirm = false
                scope.launch { onRemove() }
            }) { Text(stringResource(R.string.delete)) }
        },
        dismissButton = { TextButton(onClick = { confirm = false }) { Text(stringResource(R.string.cancel)) } }
    )
}

/** The key files of a 3DS or a Wii. The Wii U has its own rows: it also needs a key for every disc. */
@Composable
internal fun ConsoleKeysSettingsItems(platform: ConsolePlatform) {
    val context = LocalContext.current.applicationContext
    val (states, refresh) = rememberConsoleKeyStates()
    val state = states[platform] ?: ConsoleKeyFiles.State.NONE
    SettingsItem(
        icon = Icons.Rounded.Key,
        label = stringResource(R.string.console_keys_title),
        value = stringResource(when (state) {
            ConsoleKeyFiles.State.NONE -> R.string.wiiu_keys_none
            ConsoleKeyFiles.State.PARTIAL -> R.string.console_keys_partial
            ConsoleKeyFiles.State.COMPLETE -> R.string.wiiu_otp_added
        }),
        onClick = rememberConsoleKeysPicker(platform, refresh),
        helpText = stringResource(if (platform == ConsolePlatform.WII) R.string.wii_keys_desc else R.string.n3ds_keys_desc)
    )
    if (state != ConsoleKeyFiles.State.NONE) RemoveKeysItem(stringResource(R.string.console_keys_remove)) {
        withContext(Dispatchers.IO) { ConsoleKeyFiles(context).remove(platform) }
        refresh()
    }
}
