// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: LicenseRef-EmuCoreD-Proprietary
package com.sbro.emucored.ui.emulation

import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Keyboard
import com.sbro.emucored.ui.theme.style.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import com.sbro.emucored.ui.theme.style.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.collectAsState
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.unit.dp
import com.sbro.emucored.R
import com.sbro.emucored.ui.common.AppAlertDialog
import com.sbro.emucored.core.SoftwareKeyboard
import com.sbro.emucored.ui.theme.neon.neonShape
import kotlinx.coroutines.delay

@Composable
fun SoftwareKeyboardDialog(request: SoftwareKeyboard.Request) {
    val config = request.config
    var text by remember(request) { mutableStateOf(TextFieldValue(config.initialText, TextRange(config.initialText.length))) }
    var inlineError by remember(request) { mutableStateOf<String?>(null) }
    val coreError by SoftwareKeyboard.error.collectAsState()
    val keyboardController = LocalSoftwareKeyboardController.current
    val focusRequester = remember { FocusRequester() }

    val hint = config.hintText.takeIf { it.isNotBlank() }
        ?: stringResource(R.string.software_keyboard_hint)
    val fixedLengthError = stringResource(
        R.string.software_keyboard_fixed_length,
        config.maxTextLength
    )
    val maxLengthError = stringResource(
        R.string.software_keyboard_max_length,
        config.maxTextLength
    )
    val blankInputError = stringResource(R.string.software_keyboard_blank_input)
    val emptyInputError = stringResource(R.string.software_keyboard_empty_input)
    val invalidInputError = stringResource(R.string.software_keyboard_invalid_input)

    fun messageFor(error: SoftwareKeyboard.ValidationError): String = when (error) {
        SoftwareKeyboard.ValidationError.FixedLengthRequired -> fixedLengthError
        SoftwareKeyboard.ValidationError.MaxLengthExceeded -> maxLengthError
        SoftwareKeyboard.ValidationError.BlankInputNotAllowed -> blankInputError
        SoftwareKeyboard.ValidationError.EmptyInputNotAllowed -> emptyInputError
        else -> invalidInputError
    }

    fun submit() {
        val error = config.rules.checkFinal(text.text)
        if (error != SoftwareKeyboard.ValidationError.None) {
            inlineError = messageFor(error)
            return
        }
        keyboardController?.hide()
        SoftwareKeyboard.submit(text.text, config.buttonConfig)
    }

    fun updateText(candidate: TextFieldValue) {
        val limited = if (config.maxTextLength > 0 && candidate.text.length > config.maxTextLength) {
            candidate.copy(text = candidate.text.take(config.maxTextLength))
        } else {
            candidate
        }
        if (config.rules.checkTyped(limited.text) != SoftwareKeyboard.ValidationError.None) {
            return
        }
        text = limited
        inlineError = null
        SoftwareKeyboard.clearError()
    }

    val okLabel = config.buttonText.getOrNull(2)?.takeIf { it.isNotEmpty() }
        ?: stringResource(R.string.software_keyboard_ok)
    val cancelLabel = config.buttonText.getOrNull(0)?.takeIf { it.isNotEmpty() }
        ?: stringResource(R.string.software_keyboard_cancel)
    val forgotLabel = config.buttonText.getOrNull(1)?.takeIf { it.isNotEmpty() }
        ?: stringResource(R.string.software_keyboard_forgot)
    val shownError = inlineError ?: coreError

    AppAlertDialog(
        onDismissRequest = { SoftwareKeyboard.cancelPending() },
        icon = {
            Icon(
                imageVector = Icons.Rounded.Keyboard,
                contentDescription = null,
                tint = MaterialTheme.colorScheme.primary
            )
        },
        title = { Text(stringResource(R.string.software_keyboard_title)) },
        text = {
            OutlinedTextField(
                value = text,
                onValueChange = ::updateText,
                modifier = Modifier
                    .fillMaxWidth()
                    .focusRequester(focusRequester),
                label = { Text(hint) },
                singleLine = !config.multilineMode,
                minLines = 1,
                maxLines = if (config.multilineMode) 5 else 1,
                isError = shownError != null,
                supportingText = shownError?.let {
                    {
                        Text(
                            text = it,
                            color = MaterialTheme.colorScheme.error
                        )
                    }
                },
                keyboardOptions = KeyboardOptions(
                    imeAction = if (config.multilineMode) ImeAction.Default else ImeAction.Done
                ),
                keyboardActions = KeyboardActions(
                    onDone = { submit() }
                ),
                shape = neonShape(14.dp)
            )
        },
        dismissButton = when (config.buttonConfig) {
            SoftwareKeyboard.BUTTON_TRIPLE -> {
                {
                    TextButton(onClick = { SoftwareKeyboard.submit("", 0) }) {
                        Text(cancelLabel)
                    }
                    TextButton(onClick = { SoftwareKeyboard.submit("", 1) }) {
                        Text(forgotLabel)
                    }
                }
            }

            SoftwareKeyboard.BUTTON_DUAL -> {
                {
                    TextButton(onClick = { SoftwareKeyboard.submit("", 0) }) {
                        Text(cancelLabel)
                    }
                }
            }

            else -> null
        },
        confirmButton = {
            Button(onClick = ::submit, shape = neonShape(14.dp)) {
                Text(okLabel)
            }
        }
    )

    LaunchedEffect(request) {
        delay(100)
        focusRequester.requestFocus()
        keyboardController?.show()
    }
}
