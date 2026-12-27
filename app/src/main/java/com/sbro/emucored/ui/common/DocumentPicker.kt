// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common

import androidx.compose.ui.platform.UriHandler
import android.content.ActivityNotFoundException
import android.content.Context
import android.widget.Toast
import androidx.activity.result.ActivityResultLauncher
import com.sbro.emucored.R

/**
 * Launches a document picker, showing a message instead of crashing when the
 * device has no app that handles the picker intent (e.g. stripped-down ROMs
 * without DocumentsUI). This is a top crash in Android Vitals
 * (ActivityNotFoundException for ACTION_OPEN_DOCUMENT_TREE on onboarding).
 */
fun <I> ActivityResultLauncher<I>.safeLaunch(
    input: I,
    onMissingHandler: () -> Unit
) {
    try {
        launch(input)
    } catch (_: ActivityNotFoundException) {
        onMissingHandler()
    }
}

/** Opens [url], showing a message instead of crashing when the device has no browser. */
fun UriHandler.openSafely(context: Context, url: String) {
    try {
        openUri(url)
    } catch (_: IllegalArgumentException) {
        context.showLinkFailedMessage()
    } catch (_: ActivityNotFoundException) {
        context.showLinkFailedMessage()
    }
}

fun Context.showLinkFailedMessage() {
    Toast.makeText(this, getString(R.string.projects_open_failed), Toast.LENGTH_LONG).show()
}

fun Context.showNoDocumentPickerMessage() {
    Toast.makeText(this, getString(R.string.picker_no_document_handler), Toast.LENGTH_LONG).show()
}
