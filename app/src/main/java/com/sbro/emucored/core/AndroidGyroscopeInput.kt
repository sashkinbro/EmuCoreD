// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core

import android.content.Context
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.os.Handler
import android.os.HandlerThread
import android.os.Process
import android.view.Surface
import android.view.WindowManager
import kotlin.math.PI

/** The phone's motion adds to the sticks, so letting go of one does not stop the other. Next after [KeyboardMouseBindings]. */
internal const val PAD_SOURCE_GYROSCOPE = 3

/** Reads the sensor on a thread of its own: busy screens do not delay the motion, and it does not delay them. */
class AndroidGyroscopeInput(
    context: Context,
    private val onAnalog: (mode: Int, x: Float, y: Float) -> Unit
) : SensorEventListener {
    companion object {
        private const val INPUT_DEADZONE = 0.035f

        fun isModeAvailable(context: Context, mode: Int): Boolean {
            val manager = context.getSystemService(Context.SENSOR_SERVICE) as SensorManager
            return when (mode) {
                1 -> manager.getDefaultSensor(Sensor.TYPE_GYROSCOPE) != null
                2 -> manager.getDefaultSensor(Sensor.TYPE_GAME_ROTATION_VECTOR) != null
                else -> true
            }
        }
    }
    private val appContext = context.applicationContext
    private val sensorManager = appContext.getSystemService(Context.SENSOR_SERVICE) as SensorManager
    private val windowManager = appContext.getSystemService(Context.WINDOW_SERVICE) as WindowManager
    private var thread: HandlerThread? = null
    private var activeSensor: Sensor? = null
    private var mode = 0
    private var sensitivity = 1f
    private var smoothing = 0.45f
    private var invertX = false
    private var invertY = false
    private var filteredX = 0f
    private var filteredY = 0f
    private var lastSentX = 0f
    private var lastSentY = 0f
    private var wasActive = false
    private var steeringCenter = 0f
    private var hasSteeringCenter = false
    private var sampleX = 0f
    private var sampleY = 0f
    private val rotationMatrix = FloatArray(9)
    private val remappedRotationMatrix = FloatArray(9)
    private val orientationValues = FloatArray(3)

    @Synchronized fun start(mode: Int, sensitivityPercent: Int, smoothingPercent: Int, invertX: Boolean, invertY: Boolean): Boolean {
        stop()
        this.mode = mode
        this.sensitivity = sensitivityPercent.coerceIn(25, 300) / 100f
        this.smoothing = smoothingPercent.coerceIn(0, 90) / 100f
        this.invertX = invertX
        this.invertY = invertY
        filteredX = 0f
        filteredY = 0f
        lastSentX = 0f
        lastSentY = 0f
        wasActive = false
        hasSteeringCenter = false
        activeSensor = when (mode) {
            1 -> sensorManager.getDefaultSensor(Sensor.TYPE_GYROSCOPE)
            2 -> sensorManager.getDefaultSensor(Sensor.TYPE_GAME_ROTATION_VECTOR)
            else -> null
        }
        val sensor = activeSensor ?: return false
        val worker = HandlerThread("EmuCore-gyro", Process.THREAD_PRIORITY_DISPLAY).apply { start() }
        thread = worker
        return sensorManager.registerListener(this, sensor, SensorManager.SENSOR_DELAY_GAME, Handler(worker.looper))
    }

    @Synchronized fun stop() {
        activeSensor?.let { sensorManager.unregisterListener(this, it) }
        activeSensor = null
        thread?.quitSafely()
        thread = null
        hasSteeringCenter = false
        filteredX = 0f
        filteredY = 0f
        wasActive = false
        onAnalog(mode, 0f, 0f)
    }

    @Synchronized override fun onSensorChanged(event: SensorEvent) {
        // An event that was already on its way when the input stopped must not push the stick again.
        if (activeSensor == null) return
        val validSample = when (mode) {
            1 -> readAimValues(event)
            2 -> readSteeringValues(event)
            else -> false
        }
        if (!validSample) return
        var x = applyDeadzone(sampleX.coerceIn(-1f, 1f))
        var y = applyDeadzone(sampleY.coerceIn(-1f, 1f))
        if (invertX) x = -x
        if (invertY) y = -y
        val alpha = (1f - smoothing * 0.86f).coerceIn(0.16f, 1f)
        filteredX += (x - filteredX) * alpha
        filteredY += (y - filteredY) * alpha
        val outputX = filteredX.coerceIn(-1f, 1f)
        val outputY = filteredY.coerceIn(-1f, 1f)
        val active = kotlin.math.abs(outputX) > 0.004f || kotlin.math.abs(outputY) > 0.004f
        if (!active && !wasActive) return
        if (active && kotlin.math.abs(outputX - lastSentX) < 0.004f && kotlin.math.abs(outputY - lastSentY) < 0.004f) return
        val sentX = if (active) outputX else 0f
        val sentY = if (active) outputY else 0f
        lastSentX = sentX
        lastSentY = sentY
        wasActive = active
        onAnalog(mode, sentX, sentY)
    }

    private fun readAimValues(event: SensorEvent): Boolean {
        if (event.sensor.type != Sensor.TYPE_GYROSCOPE) return false
        val rotation = @Suppress("DEPRECATION") windowManager.defaultDisplay.rotation
        val gx = event.values[0]
        val gy = event.values[1]
        when (rotation) {
            Surface.ROTATION_90 -> {
                sampleX = gx
                sampleY = gy
            }
            Surface.ROTATION_270 -> {
                sampleX = -gx
                sampleY = -gy
            }
            Surface.ROTATION_180 -> {
                sampleX = gy
                sampleY = -gx
            }
            else -> {
                sampleX = -gy
                sampleY = -gx
            }
        }
        sampleX *= 0.72f * sensitivity
        sampleY *= 0.72f * sensitivity
        return true
    }

    private fun readSteeringValues(event: SensorEvent): Boolean {
        if (event.sensor.type != Sensor.TYPE_GAME_ROTATION_VECTOR) return false
        SensorManager.getRotationMatrixFromVector(rotationMatrix, event.values)
        val rotation = @Suppress("DEPRECATION") windowManager.defaultDisplay.rotation
        val axisX: Int
        val axisY: Int
        when (rotation) {
            Surface.ROTATION_90 -> {
                axisX = SensorManager.AXIS_Y
                axisY = SensorManager.AXIS_MINUS_X
            }
            Surface.ROTATION_180 -> {
                axisX = SensorManager.AXIS_MINUS_X
                axisY = SensorManager.AXIS_MINUS_Y
            }
            Surface.ROTATION_270 -> {
                axisX = SensorManager.AXIS_MINUS_Y
                axisY = SensorManager.AXIS_X
            }
            else -> {
                axisX = SensorManager.AXIS_X
                axisY = SensorManager.AXIS_Y
            }
        }
        SensorManager.remapCoordinateSystem(rotationMatrix, axisX, axisY, remappedRotationMatrix)
        val roll = SensorManager.getOrientation(remappedRotationMatrix, orientationValues)[2]
        if (!hasSteeringCenter) {
            steeringCenter = roll
            hasSteeringCenter = true
        }
        var delta = roll - steeringCenter
        while (delta > PI) delta -= (2 * PI).toFloat()
        while (delta < -PI) delta += (2 * PI).toFloat()
        val steeringRange = Math.toRadians(32.0).toFloat()
        sampleX = (delta / steeringRange * sensitivity).coerceIn(-1f, 1f)
        sampleY = 0f
        return true
    }

    private fun applyDeadzone(value: Float): Float {
        val magnitude = kotlin.math.abs(value)
        if (magnitude <= INPUT_DEADZONE) return 0f
        return kotlin.math.sign(value) * ((magnitude - INPUT_DEADZONE) / (1f - INPUT_DEADZONE))
    }

    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) = Unit
}
