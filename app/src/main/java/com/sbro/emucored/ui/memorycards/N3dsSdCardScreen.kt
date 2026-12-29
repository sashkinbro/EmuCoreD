// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.memorycards

import com.sbro.emucored.ui.common.safeLaunch
import com.sbro.emucored.ui.common.showNoDocumentPickerMessage
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.CloudDownload
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.Save
import androidx.compose.material3.*
import com.sbro.emucored.ui.theme.style.Surface
import com.sbro.emucored.ui.theme.style.FilledTonalButton
import com.sbro.emucored.ui.theme.style.OutlinedButton
import com.sbro.emucored.ui.theme.style.TextButton
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.sbro.emucored.R
import com.sbro.emucored.data.N3dsSavedGame
import com.sbro.emucored.data.N3dsSdCardRepository
import com.sbro.emucored.ui.common.AppAlertDialog
import com.sbro.emucored.ui.common.ScreenTopBar
import com.sbro.emucored.ui.common.appScreenTopPadding
import com.sbro.emucored.ui.common.navigationBarsHorizontalPaddingValues
import com.sbro.emucored.ui.theme.ScreenHorizontalPadding
import com.sbro.emucored.ui.theme.neon.LocalNeonTheme
import com.sbro.emucored.ui.theme.neon.NeonSystemBanner
import com.sbro.emucored.ui.theme.neon.neonButtonShape
import com.sbro.emucored.ui.theme.neon.neonShape
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import com.sbro.emucored.ui.common.FadingLazyColumn
import androidx.compose.foundation.rememberScrollState
import com.sbro.emucored.ui.common.fadingHorizontalScroll

@Composable
fun N3dsSdCardScreen(onBackClick: () -> Unit) {
    val context = LocalContext.current
    val repository = remember(context) { N3dsSdCardRepository(context) }
    val scope = rememberCoroutineScope()
    var saves by remember { mutableStateOf<List<N3dsSavedGame>>(emptyList()) }
    var cardExists by remember { mutableStateOf(false) }
    var isLoading by remember { mutableStateOf(true) }
    var isWorking by remember { mutableStateOf(false) }
    var showCreateDialog by remember { mutableStateOf(false) }
    val backupSuccess = stringResource(R.string.psp_memstick_backup_success)
    val backupFailure = stringResource(R.string.psp_memstick_backup_failure)
    val restoreSuccess = stringResource(R.string.psp_memstick_restore_success)
    val restoreFailure = stringResource(R.string.psp_memstick_restore_failure)
    val createSuccess = stringResource(R.string.psp_memstick_create_success)
    val createFailure = stringResource(R.string.psp_memstick_create_failure)
    val neonThemeActive = LocalNeonTheme.current

    fun refresh() {
        scope.launch {
            isLoading = true
            val result = withContext(Dispatchers.IO) {
                repository.saveDirectory.exists() to repository.saves()
            }
            cardExists = result.first
            saves = result.second
            isLoading = false
        }
    }
    LaunchedEffect(Unit) { refresh() }

    val backupLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.CreateDocument("application/zip")) { uri ->
        uri ?: return@rememberLauncherForActivityResult
        scope.launch {
            isWorking = true
            val result = withContext(Dispatchers.IO) { repository.backup(uri) }
            isWorking = false
            Toast.makeText(context, if (result) backupSuccess else backupFailure, Toast.LENGTH_SHORT).show()
        }
    }
    val restoreLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocument()) { uri ->
        uri ?: return@rememberLauncherForActivityResult
        scope.launch {
            isWorking = true
            val result = withContext(Dispatchers.IO) { repository.restore(uri) }
            isWorking = false
            Toast.makeText(context, if (result) restoreSuccess else restoreFailure, Toast.LENGTH_SHORT).show()
            refresh()
        }
    }

    if (showCreateDialog) {
        AppAlertDialog(
            onDismissRequest = { showCreateDialog = false },
            title = { Text(stringResource(R.string.psp_memstick_create_title)) },
            text = {
                Text(stringResource(R.string.psp_memstick_create_body),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant)
            },
            confirmButton = {
                TextButton(onClick = {
                    showCreateDialog = false
                    scope.launch {
                        isWorking = true
                        val created = withContext(Dispatchers.IO) { repository.ensureSdCard() }
                        isWorking = false
                        Toast.makeText(context, if (created) createSuccess else createFailure,
                            Toast.LENGTH_SHORT).show()
                        refresh()
                    }
                }) { Text(stringResource(R.string.psp_memstick_create_action)) }
            },
            dismissButton = {
                TextButton(onClick = { showCreateDialog = false }) {
                    Text(stringResource(android.R.string.cancel))
                }
            },
        )
    }

    val bottomInset = WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding()
    Box(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background)
        .padding(navigationBarsHorizontalPaddingValues())) {
        FadingLazyColumn(
            modifier = Modifier.fillMaxSize(),
            contentPadding = PaddingValues(start = ScreenHorizontalPadding,
                end = ScreenHorizontalPadding, bottom = 24.dp + bottomInset),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            item {
                ScreenTopBar(title = stringResource(R.string.psp_memstick_title),
                    onBackClick = onBackClick,
                    modifier = Modifier.padding(top = appScreenTopPadding(), bottom = 4.dp))
            }
            if (neonThemeActive) item { NeonSystemBanner() }
            if (!cardExists) item {
                Row(modifier = Modifier.fillMaxWidth().fadingHorizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    FilledTonalButton(shape = neonButtonShape(),
                        onClick = { showCreateDialog = true }, enabled = !isWorking,
                        colors = ButtonDefaults.filledTonalButtonColors(
                            containerColor = MaterialTheme.colorScheme.primary.copy(alpha = 0.18f),
                            contentColor = MaterialTheme.colorScheme.primary)) {
                        Icon(Icons.Rounded.Add, contentDescription = null)
                        Spacer(Modifier.width(8.dp))
                        Text(stringResource(R.string.psp_memstick_create_action))
                    }
                }
            }
            if (isLoading || isWorking) item {
                Surface(shape = neonShape(20.dp), color = MaterialTheme.colorScheme.surface) {
                    Row(Modifier.padding(18.dp), verticalAlignment = Alignment.CenterVertically) {
                        CircularProgressIndicator(Modifier.size(22.dp), strokeWidth = 2.dp)
                        Text(stringResource(R.string.memory_card_loading),
                            Modifier.padding(start = 12.dp),
                            color = MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                }
            }
            if (!isLoading && cardExists) item {
                Surface(modifier = Modifier.fillMaxWidth(), shape = neonShape(20.dp),
                    tonalElevation = 1.dp, shadowElevation = 3.dp,
                    color = MaterialTheme.colorScheme.surface,
                    border = BorderStroke(1.dp,
                        MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.7f))) {
                    Column(Modifier.padding(16.dp),
                        verticalArrangement = Arrangement.spacedBy(14.dp)) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Box(Modifier.size(54.dp).background(
                                MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.72f),
                                neonShape(16.dp)), contentAlignment = Alignment.Center) {
                                Icon(Icons.Rounded.Memory, contentDescription = null,
                                    tint = MaterialTheme.colorScheme.onPrimaryContainer)
                            }
                            Column(Modifier.padding(start = 14.dp),
                                verticalArrangement = Arrangement.spacedBy(4.dp)) {
                                Text(stringResource(R.string.psp_memstick_saves_count, saves.size),
                                    style = MaterialTheme.typography.titleMedium.copy(
                                        fontWeight = FontWeight.SemiBold),
                                    color = MaterialTheme.colorScheme.onSurface)
                                Text("sdmc:/",
                                    style = MaterialTheme.typography.labelMedium,
                                    color = MaterialTheme.colorScheme.primary)
                            }
                        }
                        Row(modifier = Modifier.fillMaxWidth().fadingHorizontalScroll(rememberScrollState()),
                            horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            OutlinedButton(shape = neonButtonShape(),
                                onClick = { backupLauncher.safeLaunch("EmuCoreD-3DS-SAVEDATA.zip") { context.showNoDocumentPickerMessage() } },
                                enabled = !isWorking) {
                                Icon(Icons.Rounded.Save, contentDescription = null,
                                    modifier = Modifier.size(16.dp))
                                Spacer(Modifier.width(6.dp))
                                Text(stringResource(R.string.psp_memstick_backup))
                            }
                            OutlinedButton(shape = neonButtonShape(),
                                onClick = { restoreLauncher.safeLaunch(arrayOf("application/zip", "*/*")) { context.showNoDocumentPickerMessage() } },
                                enabled = !isWorking) {
                                Icon(Icons.Rounded.CloudDownload, contentDescription = null,
                                    modifier = Modifier.size(16.dp))
                                Spacer(Modifier.width(6.dp))
                                Text(stringResource(R.string.psp_memstick_restore))
                            }
                        }
                    }
                }
            }
            if (!isLoading && !cardExists) item {
                Surface(modifier = Modifier.fillMaxWidth(), shape = neonShape(22.dp),
                    color = MaterialTheme.colorScheme.surface) {
                    Column(Modifier.padding(18.dp),
                        verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        Text(stringResource(R.string.psp_memstick_empty_card),
                            style = MaterialTheme.typography.titleLarge.copy(
                                fontWeight = FontWeight.Bold),
                            color = MaterialTheme.colorScheme.onSurface)
                        Text(stringResource(R.string.psp_memstick_create_body),
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                }
            }
            if (!isLoading && cardExists) {
                item {
                    Text(stringResource(R.string.psp_memstick_saves),
                        style = MaterialTheme.typography.titleLarge,
                        color = MaterialTheme.colorScheme.onBackground,
                        modifier = Modifier.padding(top = 10.dp))
                }
                if (saves.isEmpty()) item {
                    Surface(modifier = Modifier.fillMaxWidth(), shape = neonShape(20.dp),
                        tonalElevation = 1.dp, shadowElevation = 3.dp,
                        color = MaterialTheme.colorScheme.surface,
                        border = BorderStroke(1.dp,
                            MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.7f))) {
                        Column(Modifier.fillMaxWidth().padding(horizontal = 20.dp, vertical = 32.dp),
                            horizontalAlignment = Alignment.CenterHorizontally,
                            verticalArrangement = Arrangement.spacedBy(12.dp)) {
                            Box(Modifier.size(64.dp).background(
                                MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.72f),
                                neonShape(20.dp)), contentAlignment = Alignment.Center) {
                                Icon(Icons.Rounded.Save, contentDescription = null,
                                    modifier = Modifier.size(30.dp),
                                    tint = MaterialTheme.colorScheme.onPrimaryContainer)
                            }
                            Text(stringResource(R.string.psp_memstick_empty),
                                style = MaterialTheme.typography.titleMedium.copy(
                                    fontWeight = FontWeight.SemiBold),
                                color = MaterialTheme.colorScheme.onSurface)
                        }
                    }
                }
                items(saves, key = { it.name }) { save ->
                    Surface(shape = neonShape(16.dp),
                        color = MaterialTheme.colorScheme.surface,
                        modifier = Modifier.fillMaxWidth()) {
                        Row(Modifier.fillMaxWidth().padding(16.dp),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically) {
                            Text(save.name, Modifier.weight(1f),
                                maxLines = 1, overflow = TextOverflow.Ellipsis,
                                color = MaterialTheme.colorScheme.onSurface)
                            Text("${save.bytes / 1024} KiB",
                                color = MaterialTheme.colorScheme.onSurfaceVariant)
                        }
                    }
                }
            }
        }
    }
}
