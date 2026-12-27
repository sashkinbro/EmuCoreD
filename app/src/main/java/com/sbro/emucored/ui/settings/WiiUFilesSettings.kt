// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.settings

import com.sbro.emucored.ui.common.showNoDocumentPickerMessage
import com.sbro.emucored.ui.common.safeLaunch
import android.net.Uri
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Folder
import androidx.compose.material.icons.rounded.Key
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.Tune
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import com.sbro.emucored.R
import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.wiiu.WiiUUserFiles
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

@Composable
internal fun rememberWiiUKeyStatus(): WiiUKeyStatusState {
    val context = LocalContext.current.applicationContext
    val status = remember { mutableStateOf(WiiUUserFiles.KeyStatus(0, hasOtp = false, commonKey = false)) }
    val changes = remember { mutableIntStateOf(0) }
    LaunchedEffect(context, changes.intValue) { status.value = withContext(Dispatchers.IO) { WiiUUserFiles(context).keyStatus() } }
    return remember { WiiUKeyStatusState(status) { changes.intValue++ } }
}

internal class WiiUKeyStatusState(private val status: MutableState<WiiUUserFiles.KeyStatus>, val refresh: () -> Unit) {
    val value get() = status.value
}

@Composable
internal fun wiiUKeysText(status: WiiUUserFiles.KeyStatus, none: String): String = when {
    status.count == 0 -> none
    status.commonKey -> stringResource(R.string.wiiu_keys_count, status.count)
    else -> stringResource(R.string.wiiu_common_key_missing, status.count)
}

/** The files of the user's discs and console, which encrypted games need. The app brings none. */
@Composable
internal fun WiiUKeysSettingsItems() {
    val context = LocalContext.current.applicationContext
    val files = remember(context) { WiiUUserFiles(context) }
    val keys = rememberWiiUKeyStatus()
    val choose = rememberConsoleKeysPicker(ConsolePlatform.WIIU, keys.refresh)
    SettingsItem(
        icon = Icons.Rounded.Key,
        label = stringResource(R.string.wiiu_keys_title),
        value = wiiUKeysText(keys.value, stringResource(R.string.wiiu_keys_none)),
        onClick = choose,
        helpText = stringResource(R.string.wiiu_keys_desc)
    )
    SettingsItem(
        icon = Icons.Rounded.Memory,
        label = stringResource(R.string.wiiu_otp_title),
        value = stringResource(if (keys.value.hasOtp) R.string.wiiu_otp_added else R.string.wiiu_keys_none),
        onClick = choose,
        helpText = stringResource(R.string.wiiu_otp_desc)
    )
    if (keys.value.count > 0 || keys.value.hasOtp) RemoveKeysItem(stringResource(R.string.wiiu_files_remove)) {
        withContext(Dispatchers.IO) { files.removeKeys() }
        keys.refresh()
    }
}

/** Community packs: without the game's pack the resolution option has nothing to work with. */
@Composable
internal fun WiiUPacksSettingsItems() {
    val context = LocalContext.current.applicationContext
    val files = remember(context) { WiiUUserFiles(context) }
    val scope = rememberCoroutineScope()
    var count by remember { mutableIntStateOf(0) }
    var busy by remember { mutableStateOf(false) }
    var progress by remember { mutableStateOf<Float?>(null) }
    LaunchedEffect(files) { count = withContext(Dispatchers.IO) { files.packCount() } }
    fun install(work: () -> Int) {
        if (busy) return
        busy = true
        scope.launch {
            try {
                count = withContext(Dispatchers.IO) { work() }
            } catch (cancelled: CancellationException) {
                throw cancelled
            } catch (_: Exception) {
                Toast.makeText(context, R.string.wiiu_packs_failed, Toast.LENGTH_LONG).show()
            } finally {
                busy = false
                progress = null
            }
        }
    }
    val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        if (uri != null) install { files.importPacks(uri) }
    }
    SettingsItem(
        icon = Icons.Rounded.Tune,
        label = stringResource(R.string.wiiu_packs_title),
        value = if (count > 0) stringResource(R.string.wiiu_packs_count, count) else stringResource(R.string.wiiu_packs_download),
        onClick = { install { files.downloadPacks { progress = it } } },
        helpText = stringResource(R.string.wiiu_packs_desc),
        enabled = !busy,
        progressVisible = busy,
        progress = progress
    )
    SettingsItem(
        icon = Icons.Rounded.Folder,
        label = stringResource(R.string.wiiu_packs_title),
        value = stringResource(R.string.wiiu_packs_file),
        onClick = { picker.safeLaunch(arrayOf("application/zip", "application/x-zip-compressed", "*/*")) { context.showNoDocumentPickerMessage() } },
        helpText = stringResource(R.string.wiiu_packs_desc),
        enabled = !busy
    )
}
