// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.gcwii

import android.content.Context
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.hardware.display.DisplayManager
import android.os.Handler
import android.os.Looper
import android.view.Display
import android.view.Surface
import com.sbro.emucored.core.platform.session.EngineButton
import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.hypot

/** A jerk of the device held as one shake: games count swings, not the single peaks inside them. */
internal class ShakeDetector {
    private var lastPeakNs = Long.MIN_VALUE

    /** [x], [y] and [z] without gravity, in m/s². */
    fun update(x: Float, y: Float, z: Float, timeNs: Long): Boolean {
        if (x * x + y * y + z * z >= PEAK * PEAK) lastPeakNs = timeNs
        return lastPeakNs != Long.MIN_VALUE && timeNs - lastPeakNs < HOLD_NS
    }

    companion object {
        /** Well above walking or putting the device down, easy to reach with a flick of both hands. */
        const val PEAK = 13f
        const val HOLD_NS = 300_000_000L
    }
}

/** Turns the direction of gravity on the screen into the tilt of a remote that points at the TV. */
internal class TiltTracker {
    private var restPitch = Double.NaN
    var x = 0f; private set
    var y = 0f; private set

    /** Forgets how the device is held; the next sample becomes the level position. */
    fun reset() { restPitch = Double.NaN; x = 0f; y = 0f }

    /** Gravity sensor reading along the screen's right, top and front. True when the tilt changed. */
    fun update(right: Float, up: Float, front: Float): Boolean {
        val length = hypot(hypot(right, up), front)
        if (!length.isFinite() || length < 1f) return false
        val across = hypot(up, front)
        // Standing on its side the device has no forward tilt to speak of; keep the last one.
        val pitch = if (across > length * 0.3f) atan2(front.toDouble(), up.toDouble()) else Double.NaN
        if (restPitch.isNaN()) { if (pitch.isNaN()) return false; restPitch = pitch }
        // Lifting the left side turns the remote to the right.
        val nextX = scale(-atan2(right, across).toDouble())
        var turned = if (pitch.isNaN()) return moveTo(nextX, y) else pitch - restPitch
        if (turned > Math.PI) turned -= 2 * Math.PI else if (turned < -Math.PI) turned += 2 * Math.PI
        return moveTo(nextX, scale(turned))
    }

    private fun moveTo(nextX: Float, nextY: Float): Boolean {
        if (abs(nextX - x) < STEP && abs(nextY - y) < STEP) return false
        x = nextX; y = nextY
        return true
    }

    private fun scale(radians: Double): Float {
        val degrees = Math.toDegrees(radians)
        if (abs(degrees) <= DEAD_DEGREES) return 0f
        return ((degrees - if (degrees > 0) DEAD_DEGREES else -DEAD_DEGREES) / FULL_DEGREES).toFloat().coerceIn(-1f, 1f)
    }

    companion object {
        /** ECD's own full tilt, so the remote turns as far as the device does. */
        const val FULL_DEGREES = 85.0
        const val DEAD_DEGREES = 2.0
        const val STEP = 0.005f
    }
}

/** The device's own sensors as the first player's Wii Remote. [mode] is the `wii_motion` option. */
internal class WiiMotionSensor(
    context: Context,
    private val onShake: (Boolean) -> Unit,
    private val onTilt: (x: Float, y: Float) -> Unit
) : SensorEventListener {
    private val sensors = context.getSystemService(Context.SENSOR_SERVICE) as? SensorManager
    private val display = (context.getSystemService(Context.DISPLAY_SERVICE) as? DisplayManager)?.getDisplay(Display.DEFAULT_DISPLAY)
    private val handler = Handler(Looper.getMainLooper())
    private val shake = ShakeDetector()
    private val tilt = TiltTracker()
    private var shaking = false
    private var listening = false

    @Synchronized fun start(mode: String) {
        stop()
        val manager = sensors ?: return
        if (mode != "shake" && mode != "tilt") return
        manager.getDefaultSensor(Sensor.TYPE_LINEAR_ACCELERATION)?.let {
            listening = manager.registerListener(this, it, SensorManager.SENSOR_DELAY_GAME, handler) || listening
        }
        if (mode == "tilt") manager.getDefaultSensor(Sensor.TYPE_GRAVITY)?.let {
            listening = manager.registerListener(this, it, SensorManager.SENSOR_DELAY_GAME, handler) || listening
        }
    }

    @Synchronized fun stop() {
        if (listening) sensors?.unregisterListener(this)
        listening = false
        if (shaking) { shaking = false; onShake(false) }
        if (tilt.x != 0f || tilt.y != 0f) onTilt(0f, 0f)
        tilt.reset()
    }

    @Synchronized override fun onSensorChanged(event: SensorEvent) {
        // An event queued before stop() must not move the remote of the next game.
        if (!listening) return
        val (x, y, z) = event.values
        if (event.sensor.type == Sensor.TYPE_LINEAR_ACCELERATION) {
            val now = shake.update(x, y, z, event.timestamp)
            if (now != shaking) { shaking = now; onShake(now) }
            return
        }
        val changed = when (display?.rotation) {
            Surface.ROTATION_90 -> tilt.update(-y, x, z)
            Surface.ROTATION_180 -> tilt.update(-x, -y, z)
            Surface.ROTATION_270 -> tilt.update(y, -x, z)
            else -> tilt.update(x, y, z)
        }
        if (changed) onTilt(tilt.x, tilt.y)
    }

    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) = Unit
}

/**
 * When a finger on the picture also presses A. Every touch used to press it, so pointing at
 * something without choosing it was impossible: now a tap chooses, a moving finger only points, and
 * a finger that rests before it moves holds A, which is how games let things be dragged.
 */
internal class WiiTouchPress(
    private val later: (delayMs: Long, action: () -> Unit) -> Unit,
    private val pressA: (Boolean) -> Unit
) {
    private var touch = 0
    private var down = false
    private var moved = false
    private var held = false
    private var startX = 0
    private var startY = 0

    @Synchronized fun move(x: Int, y: Int, slop: Int) {
        if (!down) {
            down = true; moved = false; startX = x; startY = y
            val current = ++touch
            later(HOLD_MS) { hold(current) }
        } else if (abs(x - startX) > slop || abs(y - startY) > slop) moved = true
    }

    @Synchronized private fun hold(current: Int) {
        if (current != touch || !down || moved || held) return
        held = true
        pressA(true)
    }

    @Synchronized fun release() {
        if (!down) return
        down = false
        if (held) { held = false; pressA(false) }
        else if (!moved) {
            pressA(true)
            later(TAP_MS) { endTap() }
        }
    }

    @Synchronized private fun endTap() { if (!held) pressA(false) }

    @Synchronized fun reset() { touch++; down = false; moved = false; held = false }

    companion object {
        const val HOLD_MS = 200L
        /** Three frames of a 30 FPS game. */
        const val TAP_MS = 100L
    }
}

/** The controls of our motion device in the bridge. Tilts and swings are -1..1, positive right, up and forward. */
internal object WiiMove {
    const val SHAKE = 0
    const val TILT_X = 1
    const val TILT_Y = 2
    const val NUNCHUK_SHAKE = 3
    const val SWING_X = 4
    const val SWING_Y = 5
    const val SWING_FORWARD = 6
    const val COUNT = 7

    /** Which control a button moves, and which way. Null for the buttons that are really on the remote. */
    fun of(button: EngineButton): Pair<Int, Int>? = when (button) {
        EngineButton.SWING_UP -> SWING_Y to 1
        EngineButton.SWING_DOWN -> SWING_Y to -1
        EngineButton.SWING_LEFT -> SWING_X to -1
        EngineButton.SWING_RIGHT -> SWING_X to 1
        EngineButton.SWING_FORWARD -> SWING_FORWARD to 1
        EngineButton.NUNCHUK_SHAKE -> NUNCHUK_SHAKE to 1
        EngineButton.TILT_FORWARD -> TILT_Y to 1
        EngineButton.TILT_BACK -> TILT_Y to -1
        EngineButton.TILT_LEFT -> TILT_X to -1
        EngineButton.TILT_RIGHT -> TILT_X to 1
        else -> null
    }
}

/** How one player moves the remote: buttons held together with the tilt of the stick or of the device. */
internal class WiiMoves {
    private val held = HashSet<EngineButton>()
    private val base = FloatArray(WiiMove.COUNT)

    /** Returns the control that changed. */
    @Synchronized fun press(button: EngineButton, pressed: Boolean): Int {
        if (pressed) held += button else held -= button
        return requireNotNull(WiiMove.of(button)).first
    }
    @Synchronized fun tilt(x: Float, y: Float) { base[WiiMove.TILT_X] = x; base[WiiMove.TILT_Y] = y }
    @Synchronized fun at(control: Int): Float =
        (base[control] + held.mapNotNull(WiiMove::of).filter { it.first == control }.sumOf { it.second }).coerceIn(-1f, 1f)
    @Synchronized fun reset() { held.clear(); base.fill(0f) }
}
