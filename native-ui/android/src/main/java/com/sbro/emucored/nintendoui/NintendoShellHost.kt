// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.nintendoui

import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.ViewConfiguration
import kotlin.math.abs

/**
 * Host callbacks and hardware gamepad/keyboard router for the Nintendo console shell.
 * Native callbacks invoked on the GL thread are marshaled safely to the Android main Looper.
 */
object NintendoShellHost {
    const val KEY_UP = 0
    const val KEY_DOWN = 1
    const val KEY_LEFT = 2
    const val KEY_RIGHT = 3
    const val KEY_CONFIRM = 4
    const val KEY_BACK = 5
    const val KEY_OPTIONS = 6
    const val KEY_SECONDARY = 7
    const val KEY_PREV_TAB = 8
    const val KEY_NEXT_TAB = 9
    const val KEY_START = 10
    private const val KEY_HOLD_CONFIRM = 11

    const val MEM_ACTION_BACKUP = 1
    const val MEM_ACTION_DELETE = 2
    const val MEM_ACTION_REFRESH = 3

    private const val KEY_REPEAT_INTERVAL_MS = 120L
    private const val AXIS_REPEAT_DELAY_MS = 380L
    private const val AXIS_REPEAT_INTERVAL_MS = 120L

    private val mainHandler = Handler(Looper.getMainLooper())

    @Volatile
    private var gameLaunchListener: ((String) -> Unit)? = null

    @Volatile
    private var saveLaunchListener: ((String, Int) -> Unit)? = null

    @Volatile
    private var deleteSaveListener: ((Int) -> Unit)? = null

    @Volatile
    private var memorySaveActionListener: ((action: Int, filePath: String, title: String) -> Unit)? = null

    @Volatile
    private var openGameSettingsListener: ((String) -> Unit)? = null

    @Volatile
    private var settingsListener: ((IntArray) -> Unit)? = null

    @Volatile
    private var exitListener: (() -> Unit)? = null

    @Volatile
    private var keyListener: ((Int) -> Unit)? = null

    @Volatile
    private var requestRenderListener: (() -> Unit)? = null

    @Volatile
    var swapConfirmButton: Boolean = false

    /** On a TV: told whether the keys come from a remote, which has the arrows, OK and Back only. */
    @Volatile
    private var remoteListener: ((Boolean) -> Unit)? = null
    private var lastFromRemote: Boolean? = null
    private var okHeld = false
    private val okHoldReached = Runnable {
        if (okHeld) {
            okHeld = false
            keyListener?.invoke(KEY_HOLD_CONFIRM)
        }
    }

    private var lastKeyRepeatTimeMs = 0L
    private var lastRepeatedKeyCode = -1
    private val heldDirection = HeldDirection()
    private var heldDeviceId = -1

    // A held hat or stick sends no more events, so the repeats have to come from here.
    private val axisRepeat = object : Runnable {
        override fun run() {
            val listener = keyListener
            if (heldDirection.direction == HeldDirection.NONE || listener == null ||
                InputDevice.getDevice(heldDeviceId) == null
            ) {
                releaseHeldDirection()
                return
            }
            mainHandler.postDelayed(this, AXIS_REPEAT_INTERVAL_MS)
            listener(heldDirection.direction)
        }
    }

    fun setGameLaunchListener(listener: ((String) -> Unit)?) {
        gameLaunchListener = listener
    }

    fun setSaveLaunchListener(listener: ((String, Int) -> Unit)?) {
        saveLaunchListener = listener
    }

    fun setDeleteSaveListener(listener: ((Int) -> Unit)?) {
        deleteSaveListener = listener
    }

    fun setMemorySaveActionListener(listener: ((action: Int, filePath: String, title: String) -> Unit)?) {
        memorySaveActionListener = listener
    }

    fun setOpenGameSettingsListener(listener: ((String) -> Unit)?) {
        openGameSettingsListener = listener
    }

    fun setSettingsListener(listener: ((IntArray) -> Unit)?) {
        settingsListener = listener
    }

    fun setExitListener(listener: (() -> Unit)?) {
        exitListener = listener
    }

    fun setKeyListener(listener: ((Int) -> Unit)?) {
        keyListener = listener
        if (listener == null) {
            releaseHeldDirection()
            lastRepeatedKeyCode = -1
        }
    }

    /** Set on a TV only. A remote's OK then acts when it is let go, or as the options key when it is held. */
    fun setRemoteListener(listener: ((Boolean) -> Unit)?) {
        remoteListener = listener
        lastFromRemote = null
        okHeld = false
        mainHandler.removeCallbacks(okHoldReached)
    }

    private fun isRemote(event: KeyEvent): Boolean {
        val sources = event.device?.sources ?: return true
        return (sources and InputDevice.SOURCE_GAMEPAD) != InputDevice.SOURCE_GAMEPAD &&
            (sources and InputDevice.SOURCE_JOYSTICK) != InputDevice.SOURCE_JOYSTICK
    }

    /** The OK of a remote. False for every other key. */
    private fun handleRemoteOk(event: KeyEvent, listener: (Int) -> Unit): Boolean {
        val ok = event.keyCode == KeyEvent.KEYCODE_DPAD_CENTER || event.keyCode == KeyEvent.KEYCODE_ENTER ||
            event.keyCode == KeyEvent.KEYCODE_NUMPAD_ENTER
        if (!ok) return false
        if (event.action == KeyEvent.ACTION_DOWN && event.repeatCount == 0) {
            okHeld = true
            mainHandler.removeCallbacks(okHoldReached)
            mainHandler.postDelayed(okHoldReached, ViewConfiguration.getLongPressTimeout().toLong())
        } else if (event.action == KeyEvent.ACTION_UP) {
            mainHandler.removeCallbacks(okHoldReached)
            // The OK that opened the menu is let go here, but was not pressed here.
            if (okHeld && !event.isCanceled) listener(KEY_CONFIRM)
            okHeld = false
        }
        return true
    }

    /** Stops the repeats of a held direction; the return to the centre may never reach this window. */
    fun releaseHeldDirection() {
        mainHandler.removeCallbacks(axisRepeat)
        heldDirection.release()
    }

    fun setRequestRenderListener(listener: (() -> Unit)?) {
        requestRenderListener = listener
    }

    @JvmStatic
    fun onGameLaunch(gamePath: String) {
        mainHandler.post { gameLaunchListener?.invoke(gamePath) }
    }

    @JvmStatic
    fun onSaveLaunch(gamePath: String, slot: Int) {
        mainHandler.post { saveLaunchListener?.invoke(gamePath, slot) }
    }

    @JvmStatic
    fun onDeleteSave(index: Int) {
        mainHandler.post { deleteSaveListener?.invoke(index) }
    }

    @JvmStatic
    fun onMemorySaveAction(action: Int, filePath: String, title: String) {
        mainHandler.post { memorySaveActionListener?.invoke(action, filePath, title) }
    }

    @JvmStatic
    fun onOpenGameSettings(gamePath: String) {
        mainHandler.post { openGameSettingsListener?.invoke(gamePath) }
    }

    @JvmStatic
    fun onSettingsChanged(settings: IntArray) {
        val copy = settings.copyOf()
        mainHandler.post { settingsListener?.invoke(copy) }
    }

    @JvmStatic
    fun onExitRequested() {
        mainHandler.post { exitListener?.invoke() }
    }

    @JvmStatic
    fun onRequestRender() {
        requestRenderListener?.invoke()
    }

    fun handleKeyEvent(event: KeyEvent): Boolean {
        val listener = keyListener ?: return false
        remoteListener?.let { onSource ->
            val fromRemote = isRemote(event)
            if (event.action == KeyEvent.ACTION_DOWN && lastFromRemote != fromRemote) {
                lastFromRemote = fromRemote
                onSource(fromRemote)
            }
            if (fromRemote && handleRemoteOk(event, listener)) return true
        }
        val mappedCode = mapKeyCode(event.keyCode) ?: return false
        if (event.action == KeyEvent.ACTION_UP) {
            if (event.keyCode == lastRepeatedKeyCode) {
                lastRepeatedKeyCode = -1
            }
            return true
        }
        if (event.action != KeyEvent.ACTION_DOWN) {
            return true
        }
        val now = SystemClock.uptimeMillis()
        if (event.repeatCount > 0) {
            if (!isRepeatableNavigation(mappedCode)) return true
            if (event.keyCode == lastRepeatedKeyCode && (now - lastKeyRepeatTimeMs) < KEY_REPEAT_INTERVAL_MS) {
                return true
            }
        }
        lastRepeatedKeyCode = event.keyCode
        lastKeyRepeatTimeMs = now
        listener(mappedCode)
        return true
    }

    fun handleMotionEvent(event: MotionEvent): Boolean {
        val listener = keyListener ?: return false
        if ((event.source and InputDevice.SOURCE_JOYSTICK) != InputDevice.SOURCE_JOYSTICK &&
            (event.source and InputDevice.SOURCE_GAMEPAD) != InputDevice.SOURCE_GAMEPAD
        ) {
            return false
        }
        val hatX = event.getAxisValue(MotionEvent.AXIS_HAT_X)
        val hatY = event.getAxisValue(MotionEvent.AXIS_HAT_Y)
        val stickX = event.getAxisValue(MotionEvent.AXIS_X)
        val stickY = event.getAxisValue(MotionEvent.AXIS_Y)

        val ax = if (abs(hatX) > abs(stickX)) hatX else stickX
        val ay = if (abs(hatY) > abs(stickY)) hatY else stickY

        // Another gamepad lying still must not let go of the direction held on this one.
        if (heldDirection.direction != HeldDirection.NONE && event.deviceId != heldDeviceId &&
            maxOf(abs(ax), abs(ay)) < 0.5f
        ) {
            return false
        }
        if (heldDirection.update(ax, ay)) {
            mainHandler.removeCallbacks(axisRepeat)
            heldDeviceId = event.deviceId
            if (heldDirection.direction != HeldDirection.NONE) {
                mainHandler.postDelayed(axisRepeat, AXIS_REPEAT_DELAY_MS)
                listener(heldDirection.direction)
            }
        }
        return heldDirection.direction != HeldDirection.NONE
    }

    private fun isRepeatableNavigation(code: Int): Boolean =
        code == KEY_UP || code == KEY_DOWN || code == KEY_LEFT || code == KEY_RIGHT ||
            code == KEY_PREV_TAB || code == KEY_NEXT_TAB

    private fun mapKeyCode(keyCode: Int): Int? = when (keyCode) {
        KeyEvent.KEYCODE_DPAD_UP -> KEY_UP
        KeyEvent.KEYCODE_DPAD_DOWN -> KEY_DOWN
        KeyEvent.KEYCODE_DPAD_LEFT -> KEY_LEFT
        KeyEvent.KEYCODE_DPAD_RIGHT -> KEY_RIGHT
        KeyEvent.KEYCODE_DPAD_CENTER,
        KeyEvent.KEYCODE_ENTER -> KEY_CONFIRM
        KeyEvent.KEYCODE_BUTTON_A -> if (swapConfirmButton) KEY_BACK else KEY_CONFIRM
        KeyEvent.KEYCODE_BUTTON_B -> if (swapConfirmButton) KEY_CONFIRM else KEY_BACK
        // KEYCODE_BACK is handled via Compose BackHandler (including Android 13-16 predictive back)
        KeyEvent.KEYCODE_ESCAPE -> KEY_BACK
        KeyEvent.KEYCODE_BUTTON_Y,
        KeyEvent.KEYCODE_MENU,
        KeyEvent.KEYCODE_SPACE,
        KeyEvent.KEYCODE_BUTTON_SELECT -> KEY_OPTIONS
        KeyEvent.KEYCODE_BUTTON_X -> KEY_SECONDARY
        KeyEvent.KEYCODE_BUTTON_L1,
        KeyEvent.KEYCODE_BUTTON_L2,
        KeyEvent.KEYCODE_PAGE_UP -> KEY_PREV_TAB
        KeyEvent.KEYCODE_BUTTON_R1,
        KeyEvent.KEYCODE_BUTTON_R2,
        KeyEvent.KEYCODE_PAGE_DOWN -> KEY_NEXT_TAB
        KeyEvent.KEYCODE_BUTTON_START -> KEY_START
        else -> null
    }
}
