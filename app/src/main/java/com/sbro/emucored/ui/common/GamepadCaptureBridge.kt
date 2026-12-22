package com.sbro.emucored.ui.common

import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.window.DialogWindowProvider
import com.sbro.emucored.core.GamepadManager

/**
 * Lets the "press a button" dialog see sticks, triggers and a d-pad that are axes. The dialog is a
 * window of its own, so the activity never gets these events; call this inside the dialog.
 */
@Composable
fun GamepadCaptureBridge() {
    val view = LocalView.current
    DisposableEffect(view) {
        val target = (view.parent as? DialogWindowProvider)?.window?.decorView ?: view
        target.setOnGenericMotionListener { _, event -> GamepadManager.handleMotionBindingCapture(event) }
        onDispose { target.setOnGenericMotionListener(null) }
    }
}
