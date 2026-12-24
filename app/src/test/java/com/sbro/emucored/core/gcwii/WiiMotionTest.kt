package com.sbro.emucored.core.gcwii

import com.sbro.emucored.core.platform.session.EngineButton
import org.junit.Assert.*
import org.junit.Test
import kotlin.math.cos
import kotlin.math.sin

class WiiMotionTest {
    private val ms = 1_000_000L

    @Test fun aFlickIsOneShakeAndCarryingTheDeviceIsNone() {
        val shake = ShakeDetector()
        assertFalse(shake.update(3f, 4f, 2f, 0))
        assertTrue(shake.update(0f, 18f, 0f, 10 * ms))
        assertTrue("the swing passes zero between its peaks", shake.update(0f, 0f, 0f, 60 * ms))
        assertTrue(shake.update(0f, -18f, 0f, 110 * ms))
        assertTrue(shake.update(0f, 0f, 0f, 400 * ms))
        assertFalse(shake.update(0f, 0f, 0f, 411 * ms))
    }

    /** The device leaning back by [lean] and turned clockwise by [turn] degrees, as gravity on the screen. */
    private fun TiltTracker.hold(lean: Double, turn: Double): Boolean {
        val pitch = Math.toRadians(lean); val roll = Math.toRadians(turn); val g = 9.81
        return update((-g * sin(roll)).toFloat(), (g * cos(roll) * cos(pitch)).toFloat(), (g * cos(roll) * sin(pitch)).toFloat())
    }

    @Test fun tiltFollowsTheDeviceFromTheWayItWasHeldAtTheStart() {
        val tilt = TiltTracker()
        tilt.hold(40.0, 0.0)
        assertEquals(0f, tilt.x, 0f); assertEquals(0f, tilt.y, 0f)
        assertTrue(tilt.hold(40.0, 44.5))
        assertEquals("clockwise is right", 0.5f, tilt.x, 0.01f)
        assertEquals(0f, tilt.y, 0.01f)
        tilt.hold(40.0, -90.0)
        assertEquals(-1f, tilt.x, 0.01f)
        tilt.hold(84.5, 0.0)
        assertEquals("laying it flatter is forward", 0.5f, tilt.y, 0.01f)
        tilt.hold(0.0, 0.0)
        assertTrue(tilt.y < -0.4f)
        tilt.reset()
        tilt.hold(0.0, 0.0)
        assertEquals("a new start is a new level position", 0f, tilt.y, 0f)
    }

    @Test fun aRestingHandDoesNotMoveTheRemote() {
        val tilt = TiltTracker()
        tilt.hold(40.0, 0.0)
        assertFalse(tilt.hold(41.5, -1.5))
        assertFalse("no reading at all", tilt.update(0f, 0f, 0f))
    }

    private class Touch {
        val events = mutableListOf<Boolean>()
        val timers = mutableListOf<() -> Unit>()
        val press = WiiTouchPress({ _, action -> timers += action }, { events += it })
        fun elapse() { val due = timers.toList(); timers.clear(); due.forEach { it() } }
    }

    @Test fun aTapPressesAAndAMovingFingerOnlyPoints() {
        val tap = Touch()
        tap.press.move(100, 100, 20); tap.press.release()
        assertEquals(listOf(true), tap.events)
        tap.elapse()
        assertEquals(listOf(true, false), tap.events)
        val point = Touch()
        point.press.move(100, 100, 20); point.press.move(180, 100, 20)
        point.elapse(); point.press.release(); point.elapse()
        assertEquals(emptyList<Boolean>(), point.events)
    }

    @Test fun aRestingFingerHoldsAWhileItDrags() {
        val drag = Touch()
        drag.press.move(100, 100, 20); drag.press.move(105, 100, 20)
        drag.elapse()
        assertEquals(listOf(true), drag.events)
        drag.press.move(400, 300, 20)
        assertEquals(listOf(true), drag.events)
        drag.press.release()
        assertEquals(listOf(true, false), drag.events)
    }

    @Test fun aTimerOfAnEarlierTouchNeverHoldsTheNextOne() {
        val touch = Touch()
        touch.press.move(100, 100, 20); touch.press.move(300, 100, 20)
        val old = touch.timers.toList(); touch.timers.clear()
        touch.press.release()
        touch.press.move(100, 100, 20)
        old.forEach { it() }
        assertEquals(emptyList<Boolean>(), touch.events)
    }

    @Test fun r2ShakesARemoteAndStaysAButtonOfTheClassicController() {
        assertEquals(EcdGcWiiSessionEngine.SHAKE, EcdGcWiiSessionEngine.wiiButton(EngineButton.R2, false))
        assertEquals(32, EcdGcWiiSessionEngine.wiiButton(EngineButton.L2, false))
        assertEquals(40, EcdGcWiiSessionEngine.wiiButton(EngineButton.R2, true))
    }
}
