// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.saves

import com.sbro.emucored.ui.common.safeLaunch
import com.sbro.emucored.ui.common.showNoDocumentPickerMessage
import android.annotation.SuppressLint
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.CloudDownload
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Save
import com.sbro.emucored.ui.common.AppAlertDialog as AlertDialog
import androidx.compose.material3.ButtonDefaults
import com.sbro.emucored.ui.theme.style.FilledTonalButton
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import com.sbro.emucored.ui.theme.style.OutlinedButton
import com.sbro.emucored.ui.theme.style.Surface
import androidx.compose.material3.Text
import com.sbro.emucored.ui.theme.style.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.layout.ContentScale
import com.sbro.emucored.R
import com.sbro.emucored.data.SaveStateEntryInfo
import com.sbro.emucored.ui.common.gamePlatformLabelResource
import com.sbro.emucored.data.SaveStateImportFormat
import com.sbro.emucored.data.SaveStateImportPreview
import com.sbro.emucored.data.SaveStateRepository
import com.sbro.emucored.ui.common.GameCoverArt
import com.sbro.emucored.ui.common.ScreenTopBar
import com.sbro.emucored.ui.common.appScreenTopPadding
import com.sbro.emucored.ui.common.navigationBarsHorizontalPaddingValues
import com.sbro.emucored.ui.theme.ScreenHorizontalPadding
import com.sbro.emucored.ui.theme.neon.LocalNeonTheme
import com.sbro.emucored.ui.theme.neon.NeonSystemBanner
import com.sbro.emucored.ui.theme.neon.neonButtonShape
import com.sbro.emucored.ui.theme.neon.neonShape
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.text.DateFormat
import java.util.Date
import java.util.Locale
import com.sbro.emucored.ui.common.FadingLazyColumn
import androidx.compose.material.icons.rounded.SportsEsports
import androidx.compose.ui.draw.clip
import com.sbro.emucored.ui.common.GameCoverAspectRatio
import com.sbro.emucored.ui.common.gameCoverAspectRatio
import com.sbro.emucored.data.GamePlatform
import androidx.compose.material.icons.rounded.MoreVert
import com.sbro.emucored.ui.theme.style.IconButton
import com.sbro.emucored.ui.common.AppMenu
import com.sbro.emucored.ui.common.AppMenuItem
import com.sbro.emucored.ui.common.EmptyStateCard
import com.sbro.emucored.core.LocalTvUiEnvironment
import com.sbro.emucored.ui.theme.style.CircularProgressIndicator

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun SaveManagerScreen(
    gamePath: String? = null,
    gameTitle: String? = null,
    gameSerial: String? = null,
    onLoadClick: (String, Int) -> Unit,
    onBackClick: () -> Unit
) {
    val context = androidx.compose.ui.platform.LocalContext.current
    val repository = remember(context) { SaveStateRepository(context) }
    val scope = rememberCoroutineScope()
    val topInset = appScreenTopPadding()
    val bottomInset = WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding()
    val horizontalSystemBarPadding = navigationBarsHorizontalPaddingValues()
    val backupSuccessMessage = stringResource(R.string.save_manager_backup_success)
    val backupFailureMessage = stringResource(R.string.save_manager_backup_failed)
    val restoreFailureMessage = stringResource(R.string.save_manager_restore_failed)
    val importSuccessTemplate = stringResource(R.string.save_manager_import_success)
    val importPartialTemplate = stringResource(R.string.save_manager_import_partial)
    val deleteSuccessMessage = stringResource(R.string.save_manager_delete_success)
    val deleteFailureMessage = stringResource(R.string.save_manager_delete_failed)

    var snapshot by remember(context, gamePath, gameTitle, gameSerial) {
        mutableStateOf(takePreparedSaveManager(context, gamePath, gameTitle, gameSerial))
    }
    val entries = snapshot?.entries.orEmpty()
    val previewPaths = snapshot?.previews.orEmpty()
    var isWorking by remember(gamePath, gameTitle, gameSerial) { mutableStateOf(false) }
    val isPreparingEntries = snapshot == null
    var preparationFailed by remember(gamePath, gameTitle, gameSerial) { mutableStateOf(false) }
    var refreshJob by remember(gamePath, gameTitle, gameSerial) { mutableStateOf<Job?>(null) }
    val pendingDelete = remember(gamePath, gameTitle, gameSerial) { mutableStateOf<SaveStateEntryInfo?>(null) }
    var importPreview by remember(gamePath, gameTitle, gameSerial) { mutableStateOf<SaveStateImportPreview?>(null) }
    var refreshGeneration by remember(gamePath, gameTitle, gameSerial) { mutableIntStateOf(0) }

    // The newest comes first, so the games go in the order they were last saved in. Titles and serials
    // repeat from one console to another, and saves of DS games without a serial share a made-up one.
    val games = remember(entries) {
        entries.groupBy { "${it.platform?.console?.id}|${it.serial}|${it.gameTitle}" }
            .map { (key, saves) -> SavedGame(key, saves) }
    }

    val isFiltered = !gamePath.isNullOrBlank()
    val screenSubtitle = remember(isFiltered, gameTitle, entries) {
        when {
            isFiltered && entries.isNotEmpty() -> entries.first().gameTitle
            isFiltered && gameTitle.isUsableDisplayTitle() -> gameTitle
            isFiltered -> ""
            else -> null
        }
    }

    fun refresh() {
        invalidatePreparedSaveManagers()
        refreshJob?.cancel()
        val generation = refreshGeneration + 1
        refreshGeneration = generation
        refreshJob = scope.launch {
            isWorking = true
            snapshot = null
            preparationFailed = false
            try {
                val prepared = loadSaveManagerSnapshot(context.applicationContext, gamePath, gameTitle, gameSerial)
                if (refreshGeneration == generation) snapshot = prepared
            } catch (cancelled: CancellationException) { throw cancelled }
            catch (_: Exception) {
                if (refreshGeneration == generation) preparationFailed = true
            } finally {
                if (refreshGeneration == generation) isWorking = false
            }
        }
    }

    LaunchedEffect(gamePath, gameTitle, gameSerial) {
        if (snapshot == null) refresh()
    }
    DisposableEffect(gamePath, gameTitle, gameSerial) {
        onDispose { refreshJob?.cancel() }
    }

    val backupLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.CreateDocument("application/zip")
    ) { uri ->
        uri ?: return@rememberLauncherForActivityResult
        scope.launch {
            isWorking = true
            val success = withContext(Dispatchers.IO) {
                repository.backupEntries(entries, uri)
            }
            isWorking = false
            Toast.makeText(
                context,
                if (success) backupSuccessMessage else backupFailureMessage,
                Toast.LENGTH_SHORT
            ).show()
            refresh()
        }
    }

    val restoreLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument()
    ) { uri ->
        uri ?: return@rememberLauncherForActivityResult
        scope.launch {
            isWorking = true
            val preview = runCatching {
                withContext(Dispatchers.IO) {
                    repository.analyzeImport(
                        source = uri,
                        gamePath = gamePath,
                        gameSerial = gameSerial
                    )
                }
            }.onFailure { if (it is CancellationException) throw it }.getOrNull()
            isWorking = false
            if (preview == null) {
                Toast.makeText(context, restoreFailureMessage, Toast.LENGTH_SHORT).show()
            } else {
                importPreview = preview
            }
        }
    }

    importPreview?.let { preview ->
        SaveImportPreviewDialog(
            preview = preview,
            isFiltered = isFiltered,
            onDismiss = {
                repository.discardImport(preview)
                importPreview = null
            },
            onConfirm = {
                importPreview = null
                scope.launch {
                    isWorking = true
                    val result = withContext(Dispatchers.IO) { repository.importStates(preview) }
                    isWorking = false
                    val message = when {
                        result.importedCount == 0 -> restoreFailureMessage
                        result.failedCount > 0 -> String.format(
                            Locale.getDefault(),
                            importPartialTemplate,
                            result.importedCount,
                            result.failedCount
                        )
                        else -> String.format(Locale.getDefault(), importSuccessTemplate, result.importedCount)
                    }
                    Toast.makeText(context, message, Toast.LENGTH_LONG).show()
                    refresh()
                }
            }
        )
    }

    pendingDelete.value?.let { entry ->
        AlertDialog(
            onDismissRequest = { pendingDelete.value = null },
            title = { Text(stringResource(R.string.save_manager_delete_confirm_title)) },
            text = {
                Text(
                    if (entry.isAutoSave) {
                        stringResource(
                            R.string.save_manager_delete_confirm_body_named,
                            entry.gameTitle,
                            stringResource(R.string.save_manager_auto_save_label)
                        )
                    } else {
                        stringResource(
                            R.string.save_manager_delete_confirm_body,
                            entry.gameTitle,
                            entry.slot
                        )
                    }
                )
            },
            confirmButton = {
                TextButton(
                    onClick = {
                        scope.launch {
                            isWorking = true
                            val success = withContext(Dispatchers.IO) {
                                repository.deleteEntry(entry)
                            }
                            isWorking = false
                            pendingDelete.value = null
                            Toast.makeText(
                                context,
                                if (success) deleteSuccessMessage else deleteFailureMessage,
                                Toast.LENGTH_SHORT
                            ).show()
                            refresh()
                        }
                    }
                ) {
                    Text(stringResource(R.string.save_manager_delete_action))
                }
            },
            dismissButton = {
                TextButton(onClick = { pendingDelete.value = null }) {
                    Text(stringResource(android.R.string.cancel))
                }
            }
        )
    }

    val television = LocalTvUiEnvironment.current.enabled
    val backUp = {
        val fileName = if (isFiltered) "${(screenSubtitle ?: "game").replace(' ', '_')}_saves.zip" else "EmuCoreD_saves.zip"
        backupLauncher.safeLaunch(fileName) { context.showNoDocumentPickerMessage() }
    }
    val restore = {
        restoreLauncher.safeLaunch(arrayOf("application/zip", "application/octet-stream", "*/*")) { context.showNoDocumentPickerMessage() }
    }
    val neonThemeActive = LocalNeonTheme.current
    Box(
        modifier = Modifier
            .fillMaxSize()
            .background(MaterialTheme.colorScheme.background)
            .padding(horizontalSystemBarPadding)
    ) {
        FadingLazyColumn(
            modifier = Modifier.fillMaxSize(),
            contentPadding = PaddingValues(
                start = ScreenHorizontalPadding,
                end = ScreenHorizontalPadding,
                top = 0.dp,
                bottom = 36.dp + bottomInset
            ),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            if (isPreparingEntries) {
                item {
                    SaveManagerHeader(topInset, screenSubtitle, !preparationFailed, onBackClick, menu = {})
                }
                item {
                    if (preparationFailed) {
                        Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                            Text(stringResource(R.string.save_manager_list_failed), color = MaterialTheme.colorScheme.error)
                            OutlinedButton(onClick = ::refresh) { Text(stringResource(R.string.tv_storage_picker_install_retry)) }
                        }
                    } else Box(Modifier.fillMaxWidth().padding(24.dp).testTag("save-manager-loading"), contentAlignment = Alignment.Center) {
                        CircularProgressIndicator()
                    }
                }
            } else {
                item {
                    SaveManagerHeader(
                        topInset = topInset,
                        subtitle = screenSubtitle,
                        isWorking = isWorking,
                        onBackClick = onBackClick,
                        menu = {
                            if (!television) SaveManagerMenu(
                                canBackUp = entries.isNotEmpty() && !isWorking,
                                canRestore = !isWorking,
                                onBackUp = { backUp() },
                                onRestore = { restore() }
                            )
                        }
                    )
                }

                if (neonThemeActive) {
                    item {
                        NeonSystemBanner()
                    }
                }

                // On a phone both are in the menu of the bar.
                if (television) item {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(10.dp)
                    ) {
                        FilledTonalButton(
                            onClick = { backUp() },
                            enabled = entries.isNotEmpty() && !isWorking,
                            modifier = Modifier.weight(1.12f),
                            colors = ButtonDefaults.filledTonalButtonColors(
                                containerColor = MaterialTheme.colorScheme.primary.copy(alpha = 0.22f),
                                contentColor = MaterialTheme.colorScheme.primary
                            )
                        ) {
                            Icon(Icons.Rounded.Save, contentDescription = null)
                            Spacer(modifier = Modifier.width(8.dp))
                            Text(
                                text = stringResource(R.string.save_manager_backup_action),
                                style = MaterialTheme.typography.labelLarge,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis
                            )
                        }
                        OutlinedButton(
                            onClick = { restore() },
                            enabled = !isWorking,
                            modifier = Modifier.weight(0.88f),
                            colors = ButtonDefaults.outlinedButtonColors(
                                contentColor = MaterialTheme.colorScheme.onSurface
                            )
                        ) {
                            Icon(Icons.Rounded.CloudDownload, contentDescription = null)
                            Spacer(modifier = Modifier.width(8.dp))
                            Text(
                                text = stringResource(R.string.save_manager_restore_action),
                                style = MaterialTheme.typography.labelLarge,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis
                            )
                        }
                    }
                }

                if (entries.isEmpty()) {
                    item {
                        EmptyStateCard(
                            icon = Icons.Rounded.Save,
                            title = stringResource(R.string.save_manager_empty_title),
                            text = stringResource(if (isFiltered) R.string.save_manager_empty_body_game else R.string.save_manager_empty_body_all)
                        )
                    }
                } else {
                    items(games, key = { it.key }) { game ->
                        SaveGameCard(
                            game = game,
                            previews = previewPaths,
                            onLoadClick = { entry -> entry.gamePath?.let { onLoadClick(it, entry.slot) } },
                            onDeleteClick = { pendingDelete.value = it }
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun SaveImportPreviewDialog(
    preview: SaveStateImportPreview,
    isFiltered: Boolean,
    onDismiss: () -> Unit,
    onConfirm: () -> Unit
) {
    val sourceName = stringResource(R.string.save_manager_import_emucored)
    val formats = preview.candidates.map { candidate ->
        when (candidate.format) {
            SaveStateImportFormat.CURRENT -> stringResource(R.string.save_manager_import_format_current)
            SaveStateImportFormat.UNKNOWN -> stringResource(R.string.save_manager_import_format_unknown)
        }
    }.distinct().joinToString()

    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.save_manager_import_preview_title)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                Surface(
                    modifier = Modifier.fillMaxWidth(),
                    shape = neonShape(18.dp),
                    color = MaterialTheme.colorScheme.surface,
                    border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.72f))
                ) {
                    Column(
                        modifier = Modifier.padding(14.dp),
                        verticalArrangement = Arrangement.spacedBy(5.dp)
                    ) {
                        Text(
                            text = preview.displayName,
                            style = MaterialTheme.typography.titleMedium,
                            fontWeight = FontWeight.SemiBold,
                            maxLines = 2,
                            overflow = TextOverflow.Ellipsis
                        )
                        Text(
                            text = stringResource(R.string.save_manager_import_detected_source, sourceName),
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                        if (formats.isNotBlank()) {
                            Text(
                                text = stringResource(R.string.save_manager_import_detected_format, formats),
                                style = MaterialTheme.typography.bodyMedium,
                                color = MaterialTheme.colorScheme.onSurfaceVariant
                            )
                        }
                    }
                }
                Text(
                    text = stringResource(
                        if (isFiltered) R.string.save_manager_import_target_game else R.string.save_manager_import_target_library
                    ),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
                Text(
                    text = stringResource(R.string.save_manager_import_ready_count, preview.importableCount),
                    style = MaterialTheme.typography.titleMedium,
                    color = if (preview.importableCount > 0) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.error,
                    fontWeight = FontWeight.SemiBold
                )
                if (preview.skippedCount > 0) {
                    Text(
                        text = stringResource(R.string.save_manager_import_skipped_count, preview.skippedCount),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }

                if (preview.incompatibleCount > 0) {
                    Text(
                        text = stringResource(R.string.save_manager_import_incompatible_count, preview.incompatibleCount),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.error
                    )
                }
                Text(
                    text = stringResource(R.string.save_manager_import_no_overwrite_note),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        },
        confirmButton = {
            TextButton(onClick = onConfirm, enabled = preview.importableCount > 0) {
                Text(stringResource(R.string.save_manager_import_confirm))
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) {
                Text(stringResource(android.R.string.cancel))
            }
        }
    )
}

@Composable
private fun SaveManagerHeader(
    topInset: androidx.compose.ui.unit.Dp,
    subtitle: String?,
    isWorking: Boolean,
    onBackClick: () -> Unit,
    menu: @Composable () -> Unit
) {
    Column(
        modifier = Modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(top = topInset, bottom = 4.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            ScreenTopBar(
                title = stringResource(R.string.save_manager_title),
                subtitle = subtitle,
                onBackClick = onBackClick,
                modifier = Modifier.weight(1f)
            ) {
                if (isWorking) CircularProgressIndicator(Modifier.padding(end = 8.dp).size(20.dp), strokeWidth = 2.dp)
                menu()
            }
        }
    }
}

@Composable
private fun SaveManagerMenu(canBackUp: Boolean, canRestore: Boolean, onBackUp: () -> Unit, onRestore: () -> Unit) {
    var open by remember { mutableStateOf(false) }
    Box {
        IconButton(onClick = { open = true }) {
            Icon(
                Icons.Rounded.MoreVert,
                contentDescription = stringResource(R.string.settings_more_options),
                tint = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }
        AppMenu(expanded = open, onDismissRequest = { open = false }) {
            AppMenuItem(
                text = stringResource(R.string.save_manager_backup_action), icon = Icons.Rounded.Save, enabled = canBackUp,
                onClick = { open = false; onBackUp() }
            )
            AppMenuItem(
                text = stringResource(R.string.save_manager_restore_action), icon = Icons.Rounded.CloudDownload, enabled = canRestore,
                onClick = { open = false; onRestore() }
            )
        }
    }
}

private class SavedGame(val key: String, val saves: List<SaveStateEntryInfo>) {
    val title: String get() = saves.first().gameTitle
    val serial: String get() = saves.first().serial
    val platform: GamePlatform? get() = saves.first().platform
    val cover: String? get() = saves.firstNotNullOfOrNull { it.coverArtPath }
    val canLoad: Boolean get() = saves.any { it.canLoad }
    val bytes: Long = saves.sumOf { it.sizeBytes }
}

@Composable
private fun SaveGameCard(
    game: SavedGame,
    previews: Map<String, SaveStatePreview>,
    onLoadClick: (SaveStateEntryInfo) -> Unit,
    onDeleteClick: (SaveStateEntryInfo) -> Unit
) {
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(20.dp),
        tonalElevation = 1.dp,
        color = MaterialTheme.colorScheme.surface,
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.7f))
    ) {
        Column(Modifier.fillMaxWidth().padding(14.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(14.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                val coverModifier = Modifier
                    .width(46.dp)
                    .aspectRatio(gameCoverAspectRatio(game.cover, GameCoverAspectRatio))
                    .clip(neonShape(8.dp))
                if (game.cover.isNullOrBlank()) {
                    // The title does not fit here and stands beside it anyway.
                    Box(coverModifier.background(MaterialTheme.colorScheme.primary.copy(alpha = 0.10f)), contentAlignment = Alignment.Center) {
                        Icon(Icons.Rounded.SportsEsports, contentDescription = null, tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(24.dp))
                    }
                } else {
                    GameCoverArt(
                        coverPath = game.cover,
                        fallbackTitle = game.title,
                        modifier = coverModifier,
                        contentScale = ContentScale.Fit
                    )
                }
                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(3.dp)) {
                    Text(
                        text = game.title,
                        style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.SemiBold),
                        color = MaterialTheme.colorScheme.onSurface,
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis
                    )
                    // The console, the serial where it says more than the console, how many saves and their size.
                    val console = game.platform?.let { stringResource(gamePlatformLabelResource(it)) }
                    Text(
                        text = listOfNotNull(
                            console,
                            game.serial.takeUnless { it.equals(game.platform?.console?.id, true) },
                            stringResource(R.string.card_saves_count, game.saves.size),
                            formatBytes(game.bytes)
                        ).filter(String::isNotBlank).joinToString(" • "),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    if (!game.canLoad) {
                        Text(
                            text = stringResource(R.string.save_manager_load_unavailable),
                            style = MaterialTheme.typography.labelMedium,
                            color = MaterialTheme.colorScheme.error
                        )
                    }
                }
            }
            game.saves.forEach { entry ->
                SaveSlotRow(
                    entry = entry,
                    preview = previews[entry.absolutePath],
                    onLoadClick = { onLoadClick(entry) },
                    onDeleteClick = { onDeleteClick(entry) }
                )
            }
        }
    }
}

/** One save: what was on the screen, where and when it was made, and the two things to do with it. */
@Composable
private fun SaveSlotRow(
    entry: SaveStateEntryInfo,
    preview: SaveStatePreview?,
    onLoadClick: () -> Unit,
    onDeleteClick: () -> Unit
) {
    val scheme = MaterialTheme.colorScheme
    val slotName = if (entry.isAutoSave) {
        stringResource(R.string.save_manager_auto_save_label)
    } else {
        stringResource(R.string.companion_slot_label, entry.slot)
    }
    Surface(
        modifier = Modifier.fillMaxWidth().testTag("save-entry-${entry.absolutePath}"),
        shape = neonShape(14.dp),
        color = scheme.surfaceVariant.copy(alpha = 0.32f)
    ) {
        Column(Modifier.fillMaxWidth().padding(10.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                val pictureModifier = Modifier.width(112.dp).aspectRatio(16f / 9f).clip(neonShape(4.dp))
                Box(pictureModifier.background(scheme.surfaceVariant.copy(alpha = 0.42f)), contentAlignment = Alignment.Center) {
                    if (preview == null) {
                        Icon(Icons.Rounded.Save, contentDescription = null, tint = scheme.onSurfaceVariant)
                    } else {
                        GameCoverArt(
                            coverPath = preview.path,
                            fallbackTitle = "",
                            modifier = Modifier.fillMaxSize(),
                            contentScale = ContentScale.Fit
                        )
                    }
                }
                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(3.dp)) {
                    Text(
                        text = slotName,
                        style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.SemiBold),
                        color = scheme.onSurface
                    )
                    Text(
                        text = formatSaveEntryDate(entry.lastModified),
                        style = MaterialTheme.typography.bodySmall,
                        color = scheme.onSurfaceVariant,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                    Text(formatBytes(entry.sizeBytes), style = MaterialTheme.typography.bodySmall, color = scheme.onSurfaceVariant)
                }
            }
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                FilledTonalButton(
                    onClick = onLoadClick,
                    enabled = entry.canLoad,
                    shape = neonButtonShape(),
                    modifier = Modifier.weight(1f)
                ) {
                    Icon(Icons.Rounded.PlayArrow, contentDescription = null, modifier = Modifier.size(16.dp))
                    Spacer(Modifier.width(6.dp))
                    Text(stringResource(R.string.save_manager_load_action), maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
                OutlinedButton(onClick = onDeleteClick, shape = neonButtonShape(), modifier = Modifier.weight(1f)) {
                    Icon(Icons.Rounded.DeleteOutline, contentDescription = null, modifier = Modifier.size(16.dp))
                    Spacer(Modifier.width(6.dp))
                    Text(stringResource(R.string.save_manager_delete_action), maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
            }
        }
    }
}

@SuppressLint("DefaultLocale")
private fun formatBytes(bytes: Long): String {
    return when {
        bytes >= 1_073_741_824L -> String.format("%.2f GB", bytes / 1_073_741_824.0)
        bytes >= 1_048_576L -> String.format("%.1f MB", bytes / 1_048_576.0)
        bytes >= 1024L -> String.format("%.0f KB", bytes / 1024.0)
        else -> "$bytes B"
    }
}

private fun formatSaveEntryDate(timestamp: Long): String {
    return DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.SHORT)
        .format(Date(timestamp))
}

private fun String?.isUsableDisplayTitle(): Boolean {
    if (this.isNullOrBlank()) return false
    val value = this.trim()
    return !value.startsWith("content://") &&
        !value.startsWith("primary%3A", ignoreCase = true) &&
        !value.contains("%2F", ignoreCase = true) &&
        !value.contains("%3A", ignoreCase = true)
}
