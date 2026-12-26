// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common

import android.net.Uri
import android.widget.Toast
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import com.sbro.emucored.R
import com.sbro.emucored.tv.LocalTvFilePicker
import com.sbro.emucored.tv.TvFileMode
import com.sbro.emucored.tv.TvFilePurpose
import com.sbro.emucored.tv.TvFileRequest
import com.sbro.emucored.tv.TvStorageAccess
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

enum class TvStorageRequest {
    GAME_FOLDER
}

/**
 * Chooses a game folder in the TV's own file browser. The phone and tablet picker path is
 * separate and does not come through here.
 */
@Composable
fun TvStoragePickerHost(
    request: TvStorageRequest?,
    onDismiss: () -> Unit,
    onGameFolderSelected: (Uri) -> Unit
) {
    val picker = LocalTvFilePicker.current ?: return
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val unusable = stringResource(R.string.tv_storage_picker_invalid_selection)
    val dismiss by rememberUpdatedState(onDismiss)
    val selected by rememberUpdatedState(onGameFolderSelected)

    LaunchedEffect(request, picker) {
        if (request == null) return@LaunchedEffect
        val deliver = selected
        picker.open(
            TvFileRequest(
                mode = TvFileMode.FOLDER,
                purpose = TvFilePurpose.GAMES,
                onOtherApp = { onChosen ->
                    TvStorageAccess.createCompatiblePickerIntent(context, volume = null)?.let { intent ->
                        picker.launchInSystem(ActivityResultContracts.StartActivityForResult(), intent) { result ->
                            val uri = result.data?.data ?: return@launchInSystem
                            scope.launch {
                                // Cut-down firmwares sometimes return a folder that cannot be read.
                                if (withContext(Dispatchers.IO) { TvStorageAccess.isUsableTreeUri(context, uri) }) onChosen(listOf(uri))
                                else Toast.makeText(context, unusable, Toast.LENGTH_LONG).show()
                            }
                        }
                    }
                }
            ) { chosen ->
                dismiss()
                chosen.firstOrNull()?.let(deliver)
            }
        )
    }
}
