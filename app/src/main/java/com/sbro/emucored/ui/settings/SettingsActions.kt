// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.settings

import android.content.Intent
import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.runtime.Composable
import androidx.compose.runtime.MutableIntState
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.LocalContext
import com.sbro.emucored.core.CameraSettingsStore
import com.sbro.emucored.data.UiSoundKind
import com.sbro.emucored.ui.common.safeLaunch
import com.sbro.emucored.ui.common.showNoDocumentPickerMessage

/** What the tabs ask the screen around them for. The places that don't exist everywhere can be null. */
@Stable
internal class SettingsActions(
    val launchGamePicker: () -> Unit,
    val openEmulatorDataLocationDialog: () -> Unit,
    val launchHomeBackgroundPicker: () -> Unit,
    val launchSideArtworkPicker: () -> Unit,
    val launchCustomFontPicker: () -> Unit,
    val launchCustomSoundPicker: (UiSoundKind) -> Unit,
    val launchShaderPackPicker: () -> Unit,
    val onOpenCoverUrlEditor: () -> Unit,
    val onClearCoverCache: () -> Unit,
    val onResetCustomCovers: () -> Unit,
    val launchSettingsBackupExport: () -> Unit,
    val launchSettingsBackupImport: () -> Unit,
    val launchCloudBackup: () -> Unit,
    val openLanguageSheet: () -> Unit,
    val onRequestGamepadBinding: (padIndex: Int, actionId: String) -> Unit,
    val onOpenGamepadAssignment: () -> Unit,
    val onOpenProTab: () -> Unit,
    val onOpenControlsLayoutEditor: (() -> Unit)?,
    val onOpenGpuDriver: (() -> Unit)?,
    val onOpenFileManager: (() -> Unit)?,
    val onOpenThemeManager: (() -> Unit)?,
    val onOpenTouchControlCreator: (() -> Unit)?
)

/** What the parts of the tabs share and must not lose when they are scrolled away. */
@Stable
internal class SettingsTabState(
    val gamepadPadIndex: MutableIntState,
    // Camera settings are stored outside the ViewModel: they are only pushed to
    // the core when a game session starts.
    val cameraSettingsVersion: MutableIntState,
    val pickCameraImage: (slot: Int) -> Unit
)

@Composable
internal fun rememberSettingsTabState(): SettingsTabState {
    val context = LocalContext.current
    val gamepadPadIndex = rememberSaveable { mutableIntStateOf(0) }
    val cameraSettingsVersion = remember { mutableIntStateOf(0) }
    var cameraPickerSlot by rememberSaveable { mutableIntStateOf(-1) }
    val cameraImagePicker = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument()
    ) { uri: Uri? ->
        val slot = cameraPickerSlot
        cameraPickerSlot = -1
        if (uri != null && slot in 0..2) {
            val _ = runCatching {
                context.contentResolver.takePersistableUriPermission(
                    uri, Intent.FLAG_GRANT_READ_URI_PERMISSION
                )
            }
            CameraSettingsStore.setConfig(
                context,
                slot,
                CameraSettingsStore.config(context, slot)
                    .copy(enabled = true, imagePath = uri.toString())
            )
            cameraSettingsVersion.intValue++
        }
    }
    return remember(context) {
        SettingsTabState(gamepadPadIndex, cameraSettingsVersion) { slot ->
            cameraPickerSlot = slot
            cameraImagePicker.safeLaunch(arrayOf("image/*")) { context.showNoDocumentPickerMessage() }
        }
    }
}
