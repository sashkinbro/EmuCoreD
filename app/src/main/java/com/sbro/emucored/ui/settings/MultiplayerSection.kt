// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.settings

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.text.input.TextObfuscationMode
import androidx.compose.foundation.text.input.rememberTextFieldState
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.CallReceived
import androidx.compose.material.icons.automirrored.rounded.ExitToApp
import androidx.compose.material.icons.automirrored.rounded.Send
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Language
import androidx.compose.material.icons.rounded.Refresh
import com.sbro.emucored.ui.common.AppAlertDialog as AlertDialog
import androidx.compose.material3.OutlinedSecureTextField
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import com.sbro.emucored.ui.theme.style.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import com.sbro.emucored.R
import com.sbro.emucored.core.CoreRuntime
import com.sbro.emucored.core.NetPlayManager
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** ECD Room multiplayer controls shown in the settings Network tab. */
@Composable
fun MultiplayerSettingsSection(active: Boolean = true) {
    val scope = rememberCoroutineScope()
    var joined by remember { mutableStateOf(false) }
    var hosting by remember { mutableStateOf(false) }
    var roomName by remember { mutableStateOf("") }
    var members by remember { mutableStateOf(listOf<String>()) }
    var publicRooms by remember { mutableStateOf(listOf<NetPlayManager.PublicRoom>()) }
    var errorText by remember { mutableStateOf<String?>(null) }
    var showHostDialog by remember { mutableStateOf(false) }
    var showJoinDialog by remember { mutableStateOf(false) }
    val chat = remember { mutableStateListOf<String>() }
    val errorLabel = stringResource(R.string.settings_multiplayer_error)

    fun refreshStatus() {
        scope.launch {
            val status = withContext(Dispatchers.IO) {
                Triple(
                    NetPlayManager.isJoined(),
                    NetPlayManager.isHosting(),
                    NetPlayManager.roomInfo()
                )
            }
            joined = status.first
            hosting = status.second
            roomName = status.third?.name.orEmpty()
            members = status.third?.members.orEmpty()
        }
    }

    LaunchedEffect(active) {
        if (!active) return@LaunchedEffect
        withContext(Dispatchers.IO) { NetPlayManager.init() }
        refreshStatus()
        while (isActive) {
            val message = withContext(Dispatchers.IO) { NetPlayManager.roomInfo() }
            val event = CoreRuntime.netPlayEvents.receiveCatching()
            if (event.isSuccess) {
                val text = event.getOrNull().orEmpty()
                if (text.isNotBlank()) chat.add(text)
                refreshStatus()
            }
            delay(500)
        }
    }

    SettingsSection(title = stringResource(R.string.settings_multiplayer_title)) {
        SettingsItem(
            icon = Icons.Rounded.Language,
            label = stringResource(R.string.settings_multiplayer_title),
            value = when {
                hosting -> stringResource(R.string.settings_multiplayer_status_hosting)
                joined -> stringResource(R.string.settings_multiplayer_status_joined)
                else -> stringResource(R.string.settings_multiplayer_status_offline)
            },
            onClick = {}
        )
        errorText?.let { message ->
            SettingsItem(
                icon = Icons.Rounded.Language,
                label = stringResource(R.string.settings_multiplayer_error),
                value = message,
                onClick = { errorText = null }
            )
        }

        if (!joined) {
            SettingsItem(
                icon = Icons.Rounded.Add,
                label = stringResource(R.string.settings_multiplayer_host),
                value = stringResource(R.string.settings_multiplayer_hosted_hint),
                onClick = { showHostDialog = true }
            )
            SettingsItem(
                icon = Icons.AutoMirrored.Rounded.CallReceived,
                label = stringResource(R.string.settings_multiplayer_join),
                value = "",
                onClick = { showJoinDialog = true }
            )
        } else {
            SettingsItem(
                icon = Icons.AutoMirrored.Rounded.ExitToApp,
                label = stringResource(R.string.settings_multiplayer_leave),
                value = roomName,
                onClick = {
                    scope.launch {
                        withContext(Dispatchers.IO) { NetPlayManager.leaveRoom() }
                        chat.clear()
                        refreshStatus()
                    }
                }
            )
            if (members.isNotEmpty()) {
                SettingsItem(
                    icon = Icons.Rounded.Language,
                    label = stringResource(R.string.settings_multiplayer_members),
                    value = members.joinToString(", "),
                    onClick = {}
                )
            }
        }

        SettingsItem(
            icon = Icons.Rounded.Refresh,
            label = stringResource(R.string.settings_multiplayer_refresh),
            value = stringResource(R.string.settings_multiplayer_public_rooms),
            onClick = {
                scope.launch {
                    publicRooms = withContext(Dispatchers.IO) { NetPlayManager.publicRooms() }
                }
            }
        )
        if (publicRooms.isEmpty()) {
            SettingsItem(
                icon = Icons.Rounded.Refresh,
                label = stringResource(R.string.settings_multiplayer_public_rooms),
                value = stringResource(R.string.settings_multiplayer_no_rooms),
                onClick = {}
            )
        } else {
            publicRooms.forEach { room ->
                SettingsItem(
                    icon = Icons.Rounded.Language,
                    label = room.name,
                    value = "${room.owner} - ${room.gameName} (${room.maxPlayers})",
                    onClick = {
                        scope.launch {
                            withContext(Dispatchers.IO) {
                                NetPlayManager.joinRoom(
                                    room.ip,
                                    room.port,
                                    "EmuCoreD",
                                    ""
                                )
                            }
                            refreshStatus()
                        }
                    }
                )
            }
        }

        if (joined) {
            var message by remember { mutableStateOf("") }
            SettingsItem(
                icon = Icons.AutoMirrored.Rounded.Send,
                label = stringResource(R.string.settings_multiplayer_message),
                value = chat.lastOrNull().orEmpty(),
                onClick = {}
            )
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                OutlinedTextField(
                    value = message,
                    onValueChange = { message = it },
                    modifier = Modifier.weight(1f),
                    singleLine = true,
                    placeholder = { Text(stringResource(R.string.settings_multiplayer_message)) }
                )
                TextButton(onClick = {
                    val outgoing = message.trim()
                    if (outgoing.isNotEmpty()) {
                        scope.launch {
                            withContext(Dispatchers.IO) { NetPlayManager.sendChat(outgoing) }
                        }
                        chat.add(outgoing)
                        message = ""
                    }
                }) {
                    Text(stringResource(R.string.settings_multiplayer_send))
                }
            }
        }
    }

    if (showHostDialog) {
        RoomFormDialog(
            title = stringResource(R.string.settings_multiplayer_host),
            confirmLabel = stringResource(R.string.settings_multiplayer_host_action),
            onDismiss = { showHostDialog = false },
            onConfirm = { room, password, port, maxPlayers ->
                showHostDialog = false
                scope.launch {
                    val result = withContext(Dispatchers.IO) {
                        NetPlayManager.createRoom(
                            "0.0.0.0",
                            port,
                            "EmuCoreD",
                            "",
                            0L,
                            password,
                            room,
                            maxPlayers
                        )
                    }
                    if (result != 0) {
                        errorText = errorLabel
                    }
                    refreshStatus()
                }
            }
        )
    }

    if (showJoinDialog) {
        RoomFormDialog(
            title = stringResource(R.string.settings_multiplayer_join),
            confirmLabel = stringResource(R.string.settings_multiplayer_join_action),
            onDismiss = { showJoinDialog = false },
            onConfirm = { address, password, port, _ ->
                showJoinDialog = false
                scope.launch {
                    val result = withContext(Dispatchers.IO) {
                        NetPlayManager.joinRoom(address, port, "EmuCoreD", password)
                    }
                    if (result != 0) {
                        errorText = errorLabel
                    }
                    refreshStatus()
                }
            }
        )
    }
}

@Composable
private fun RoomFormDialog(
    title: String,
    confirmLabel: String,
    onDismiss: () -> Unit,
    onConfirm: (String, String, Int, Int) -> Unit
) {
    var first by remember { mutableStateOf("") }
    val passwordState = rememberTextFieldState()
    var port by remember { mutableStateOf("45454") }
    var maxPlayers by remember { mutableStateOf("8") }
    val isHost = title == stringResource(R.string.settings_multiplayer_host)

    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(title) },
        text = {
            androidx.compose.foundation.layout.Column(
                verticalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                OutlinedTextField(
                    value = first,
                    onValueChange = { first = it },
                    singleLine = true,
                    label = {
                        Text(
                            stringResource(
                                if (isHost) R.string.settings_multiplayer_room_name
                                else R.string.settings_multiplayer_address
                            )
                        )
                    }
                )
                OutlinedSecureTextField(
                    state = passwordState,
                    textObfuscationMode = TextObfuscationMode.Hidden,
                    label = { Text(stringResource(R.string.settings_multiplayer_password)) }
                )
                OutlinedTextField(
                    value = port,
                    onValueChange = { port = it.filter(Char::isDigit).take(5) },
                    singleLine = true,
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                    label = { Text(stringResource(R.string.settings_multiplayer_port)) }
                )
                if (isHost) {
                    OutlinedTextField(
                        value = maxPlayers,
                        onValueChange = { maxPlayers = it.filter(Char::isDigit).take(2) },
                        singleLine = true,
                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                        label = { Text(stringResource(R.string.settings_multiplayer_max_players)) }
                    )
                }
            }
        },
        confirmButton = {
            TextButton(
                onClick = {
                    onConfirm(
                        first.trim(),
                        passwordState.text.toString(),
                        port.toIntOrNull() ?: 45454,
                        maxPlayers.toIntOrNull() ?: 8
                    )
                },
                enabled = first.isNotBlank()
            ) {
                Text(confirmLabel)
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) {
                Text(stringResource(android.R.string.cancel))
            }
        }
    )
}


