package com.sbro.emucored.ui.settings

import android.net.Uri
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.Folder
import androidx.compose.material.icons.rounded.Key
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.Tune
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.MutableState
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
import com.sbro.emucored.core.wiiu.WiiUUserFiles
import com.sbro.emucored.ui.common.AppAlertDialog
import com.sbro.emucored.ui.theme.style.TextButton
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** Lets the user choose a keys.txt; [onAdded] runs once its keys are there. Returns what opens the chooser. */
@Composable
internal fun rememberWiiUKeysPicker(onAdded: () -> Unit): () -> Unit {
    val context = LocalContext.current.applicationContext
    val scope = rememberCoroutineScope()
    val added by rememberUpdatedState(onAdded)
    val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        if (uri != null) scope.launch {
            val count = withContext(Dispatchers.IO) { runCatching { WiiUUserFiles(context).importKeys(uri) }.getOrNull() }
            if (count == null) Toast.makeText(context, R.string.wiiu_keys_invalid, Toast.LENGTH_LONG).show() else added()
        }
    }
    // Some file managers call a .txt something else, so every file can be chosen; its content decides.
    return { picker.launch(arrayOf("*/*")) }
}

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
    val scope = rememberCoroutineScope()
    val keys = rememberWiiUKeyStatus()
    val chooseKeys = rememberWiiUKeysPicker(keys.refresh)
    val otpPicker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        if (uri != null) scope.launch {
            val added = withContext(Dispatchers.IO) { runCatching { files.importOtp(uri) }.getOrDefault(false) }
            if (added) keys.refresh() else Toast.makeText(context, R.string.wiiu_otp_invalid, Toast.LENGTH_LONG).show()
        }
    }
    SettingsItem(
        icon = Icons.Rounded.Key,
        label = stringResource(R.string.wiiu_keys_title),
        value = wiiUKeysText(keys.value, stringResource(R.string.wiiu_keys_none)),
        onClick = chooseKeys,
        helpText = stringResource(R.string.wiiu_keys_desc)
    )
    SettingsItem(
        icon = Icons.Rounded.Memory,
        label = stringResource(R.string.wiiu_otp_title),
        value = stringResource(if (keys.value.hasOtp) R.string.wiiu_otp_added else R.string.wiiu_keys_none),
        onClick = { otpPicker.launch(arrayOf("*/*")) },
        helpText = stringResource(R.string.wiiu_otp_desc)
    )
    if (keys.value.count > 0 || keys.value.hasOtp) {
        var confirm by remember { mutableStateOf(false) }
        SettingsItem(
            icon = Icons.Rounded.DeleteOutline,
            label = stringResource(R.string.wiiu_files_remove),
            value = "",
            onClick = { confirm = true }
        )
        if (confirm) AppAlertDialog(
            onDismissRequest = { confirm = false },
            title = { Text(stringResource(R.string.wiiu_files_remove)) },
            confirmButton = {
                TextButton(onClick = {
                    confirm = false
                    scope.launch {
                        withContext(Dispatchers.IO) { files.removeKeys() }
                        keys.refresh()
                    }
                }) { Text(stringResource(R.string.delete)) }
            },
            dismissButton = { TextButton(onClick = { confirm = false }) { Text(stringResource(R.string.cancel)) } }
        )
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
        onClick = { picker.launch(arrayOf("application/zip", "application/x-zip-compressed", "application/octet-stream")) },
        helpText = stringResource(R.string.wiiu_packs_desc),
        enabled = !busy
    )
}
