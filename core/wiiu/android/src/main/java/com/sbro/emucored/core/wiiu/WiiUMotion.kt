// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import android.content.Context
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.hardware.display.DisplayManager
import android.os.Handler
import android.os.HandlerThread
import android.view.Display
import android.view.Surface

/** The device's own gyroscope and accelerometer as the GamePad's. Read here so that samples never cross processes. */
internal class WiiUMotion(context: Context, private val send: (Long, FloatArray, FloatArray) -> Unit) : SensorEventListener {
    private val sensors = context.getSystemService(Context.SENSOR_SERVICE) as SensorManager
    private val display = (context.getSystemService(Context.DISPLAY_SERVICE) as DisplayManager).getDisplay(Display.DEFAULT_DISPLAY)
    private var thread: HandlerThread? = null
    private val gyro = FloatArray(3)
    private val accel = FloatArray(3)
    private var hasGyro = false
    private var hasAccel = false
    private var tiltOnly = false

    @Synchronized fun listen(on: Boolean) {
        if (on == (thread != null)) return
        if (on) {
            val accelerometer = sensors.getDefaultSensor(Sensor.TYPE_ACCELEROMETER) ?: return
            val gyroscope = sensors.getDefaultSensor(Sensor.TYPE_GYROSCOPE)
            // many phones have no gyroscope: the tilt alone is still enough to steer
            tiltOnly = gyroscope == null
            if (tiltOnly) gyro.fill(Float.NaN)
            val started = HandlerThread("WiiU-Motion").apply { start() }
            thread = started
            val handler = Handler(started.looper)
            if (gyroscope != null) sensors.registerListener(this, gyroscope, SensorManager.SENSOR_DELAY_GAME, handler)
            sensors.registerListener(this, accelerometer, SensorManager.SENSOR_DELAY_GAME, handler)
        } else {
            sensors.unregisterListener(this)
            thread?.quitSafely()
            thread = null
        }
    }

    override fun onSensorChanged(event: SensorEvent) {
        val rotation = display?.rotation ?: Surface.ROTATION_0
        if (event.sensor.type == Sensor.TYPE_GYROSCOPE) { toScreen(event.values, rotation, 1f, gyro); hasGyro = true }
        else { toScreen(event.values, rotation, 1f / SensorManager.GRAVITY_EARTH, accel); hasAccel = true }
        if (!hasAccel || (!hasGyro && !tiltOnly)) return
        hasGyro = false
        hasAccel = false
        send(event.timestamp, gyro, accel)
    }
    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) = Unit

    companion object {
        /** From the device's axes to those of the screen as it is held now. */
        fun toScreen(device: FloatArray, rotation: Int, scale: Float, screen: FloatArray) {
            val x = device[0] * scale
            val y = device[1] * scale
            when (rotation) {
                Surface.ROTATION_90 -> { screen[0] = -y; screen[1] = x }
                Surface.ROTATION_180 -> { screen[0] = -x; screen[1] = -y }
                Surface.ROTATION_270 -> { screen[0] = y; screen[1] = -x }
                else -> { screen[0] = x; screen[1] = y }
            }
            screen[2] = device[2] * scale
        }
    }
}
