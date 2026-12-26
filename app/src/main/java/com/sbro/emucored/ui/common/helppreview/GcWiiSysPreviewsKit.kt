// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Canvas
import android.graphics.DashPathEffect
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.graphics.Typeface
import com.sbro.emucored.ui.common.helppreview.EmuKit.AMBER
import com.sbro.emucored.ui.common.helppreview.EmuKit.CORAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.GOLD
import com.sbro.emucored.ui.common.helppreview.EmuKit.GREEN
import com.sbro.emucored.ui.common.helppreview.EmuKit.INK
import com.sbro.emucored.ui.common.helppreview.EmuKit.MUTED
import com.sbro.emucored.ui.common.helppreview.EmuKit.TEAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.alpha
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * Drawing pieces shared by the ECD (GameCube / Wii) system previews and the EmuCoreD app previews:
 * memory sticks, packets on a route, host-core lanes, audio waveforms, a level meter and the 3DS
 * clamshell. Sizes are in `u`, a hundredth of the picture height. Colours come from [EmuKit].
 */
internal object Dsk {
    const val PANEL = 0xFF172231.toInt()
    const val PANEL_HI = 0xFF22324A.toInt()
    const val FAINT = 0xFF33404F.toInt()
    const val CPU_C = TEAL
    const val GPU_C = 0xFF4E9DFF.toInt()
    const val DSP_C = AMBER

    val fill = TonedPaint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.FILL }
    val stroke = TonedPaint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
        strokeJoin = Paint.Join.ROUND
    }
    val dash = TonedPaint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
    }
    val text = TonedPaint(Paint.ANTI_ALIAS_FLAG).apply {
        typeface = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)
        textAlign = Paint.Align.CENTER
        fontFeatureSettings = "tnum"
    }
    val path = Path()
    val rect = RectF()
    private var dashKey = -1f

    fun frac(v: Float) = v - floor(v)
    fun smooth(a: Float, b: Float, x: Float) = MiniScene.smooth(a, b, x)
    fun mix(a: Int, b: Int, f: Float) = MiniScene.mix(a, b, f)
    fun window(p: Float, a: Float, b: Float, c: Float, d: Float) = smooth(a, b, p) * (1f - smooth(c, d, p))

    fun rr(c: Canvas, l: Float, t: Float, r: Float, b: Float, rad: Float, color: Int) {
        fill.color = color
        rect.set(l, t, r, b)
        c.drawRoundRect(rect, rad, rad, fill)
    }

    fun rrStroke(c: Canvas, l: Float, t: Float, r: Float, b: Float, rad: Float, color: Int, width: Float) {
        stroke.color = color
        stroke.strokeWidth = width
        rect.set(l, t, r, b)
        c.drawRoundRect(rect, rad, rad, stroke)
    }

    fun line(c: Canvas, x0: Float, y0: Float, x1: Float, y1: Float, color: Int, width: Float) {
        stroke.color = color
        stroke.strokeWidth = width
        c.drawLine(x0, y0, x1, y1, stroke)
    }

    fun dashed(c: Canvas, x0: Float, y0: Float, x1: Float, y1: Float, color: Int, width: Float) {
        if (dashKey != width) {
            dashKey = width
            dash.pathEffect = DashPathEffect(floatArrayOf(width * 2.2f, width * 2.2f), 0f)
        }
        dash.color = color
        dash.strokeWidth = width
        c.drawLine(x0, y0, x1, y1, dash)
    }

    fun dot(c: Canvas, x: Float, y: Float, r: Float, color: Int) {
        fill.color = color
        c.drawCircle(x, y, r, fill)
    }

    /** Text centred on (x, cy). Only numbers, units and technical tokens are ever passed here. */
    fun label(c: Canvas, s: String, x: Float, cy: Float, size: Float, color: Int, align: Paint.Align = Paint.Align.CENTER) {
        text.textSize = size
        text.color = color
        text.textAlign = align
        c.drawText(s, x, cy - (text.ascent() + text.descent()) / 2f, text)
    }

    fun textWidth(s: String, size: Float): Float {
        text.textSize = size
        return text.measureText(s)
    }

    /** A small rounded tag with a technical token ("LLE", "1.5×") in it. */
    fun tag(c: Canvas, s: String, cx: Float, cy: Float, size: Float, color: Int, filled: Boolean = false) {
        val tw = textWidth(s, size)
        val ph = size * 1.55f
        val pw = tw + size * 1.1f
        rect.set(cx - pw / 2f, cy - ph / 2f, cx + pw / 2f, cy + ph / 2f)
        fill.color = if (filled) alpha(color, 0.9f) else 0xE00B121B.toInt()
        c.drawRoundRect(rect, ph / 2f, ph / 2f, fill)
        stroke.color = alpha(color, 0.75f)
        stroke.strokeWidth = size * 0.1f
        c.drawRoundRect(rect, ph / 2f, ph / 2f, stroke)
        label(c, s, cx, cy, size, if (filled) 0xFF0B121B.toInt() else color)
    }

    /** A RAM stick: a green board with black chips and a gold edge. */
    fun ram(c: Canvas, cx: Float, cy: Float, rw: Float, rh: Float, u: Float, lit: Float = 0f) {
        EmuKit.glow(c, cx, cy, rh * 0.5f, alpha(GREEN, 0.25f), lit)
        rr(c, cx - rw / 2f, cy - rh / 2f, cx + rw / 2f, cy + rh / 2f, u, 0xFF1C5B47.toInt())
        for (k in 0 until 3) {
            val x0 = cx - rw / 2f + rw * (0.08f + 0.31f * k)
            rr(c, x0, cy - rh * 0.32f, x0 + rw * 0.22f, cy + rh * 0.12f, u * 0.3f, 0xFF0E1218.toInt())
        }
        fill.color = GOLD
        var px = cx - rw / 2f + rw * 0.06f
        while (px < cx + rw / 2f - rw * 0.06f) {
            c.drawRect(px, cy + rh * 0.3f, px + rw * 0.04f, cy + rh / 2f, fill)
            px += rw * 0.075f
        }
    }

    /** A lane between points, a soft wide halo with a thin bright core. */
    fun lane(c: Canvas, p: Path, color: Int, u: Float, strength: Float = 1f) {
        stroke.color = alpha(color, 0.16f * strength)
        stroke.strokeWidth = u * 4.5f
        c.drawPath(p, stroke)
        stroke.color = alpha(color, 0.55f * strength)
        stroke.strokeWidth = u * 0.7f
        c.drawPath(p, stroke)
    }

    // ---- Routes: packets travelling along a polyline ------------------------------------------------

    val route = FloatArray(24)
    private val segLen = FloatArray(12)
    var routeCount = 0
        private set
    var routeLength = 0f
        private set
    val point = FloatArray(2)

    /** Sets the route to the given x, y pairs and measures it. */
    fun setRoute(vararg xy: Float) {
        routeCount = xy.size / 2
        for (i in xy.indices) route[i] = xy[i]
        var total = 0f
        for (i in 0 until routeCount - 1) {
            val dx = route[i * 2 + 2] - route[i * 2]
            val dy = route[i * 2 + 3] - route[i * 2 + 1]
            segLen[i] = sqrt(dx * dx + dy * dy)
            total += segLen[i]
        }
        routeLength = total
    }

    fun routePath(): Path {
        path.reset()
        path.moveTo(route[0], route[1])
        for (i in 1 until routeCount) path.lineTo(route[i * 2], route[i * 2 + 1])
        return path
    }

    /** Puts [point] at the share [k] (0..1) of the route. */
    fun along(k: Float) {
        var left = k.coerceIn(0f, 1f) * routeLength
        for (i in 0 until routeCount - 1) {
            val len = segLen[i]
            if (left <= len || i == routeCount - 2) {
                val f = if (len > 0f) (left / len).coerceIn(0f, 1f) else 0f
                point[0] = route[i * 2] + (route[i * 2 + 2] - route[i * 2]) * f
                point[1] = route[i * 2 + 1] + (route[i * 2 + 3] - route[i * 2 + 1]) * f
                return
            }
            left -= len
        }
    }

    // ---- Host-core lanes (timelines) --------------------------------------------------------------

    /** A horizontal timeline lane with its core chip on the left; returns nothing, draws the rail. */
    fun coreLane(c: Canvas, x0: Float, x1: Float, cy: Float, laneH: Float, tag: String, u: Float, lit: Float = 1f) {
        EmuKit.chip(c, x0 - laneH * 0.95f, cy, laneH * 0.9f, if (lit > 0.5f) INK else MUTED, tag, u, lit)
        rr(c, x0, cy - laneH / 2f, x1, cy + laneH / 2f, laneH * 0.25f, alpha(PANEL, 0.9f))
    }

    /** A block of work on a lane, clipped to [x0]..[x1]; [tag] is drawn if it fits. */
    fun work(c: Canvas, x0: Float, x1: Float, l: Float, r: Float, cy: Float, laneH: Float, color: Int, tag: String?, u: Float) {
        val a = max(l, x0)
        val b = min(r, x1)
        if (b - a < u * 0.6f) return
        val top = cy - laneH * 0.36f
        val bot = cy + laneH * 0.36f
        rr(c, a, top, b, bot, laneH * 0.18f, alpha(color, 0.9f))
        rr(c, a + u * 0.5f, top + laneH * 0.08f, b - u * 0.5f, top + laneH * 0.2f, laneH * 0.06f, 0x40FFFFFF)
        if (tag != null) {
            val size = laneH * 0.42f
            if (textWidth(tag, size) < b - a - u * 1.5f) label(c, tag, (a + b) / 2f, cy + laneH * 0.02f, size, 0xFF0B121B.toInt())
        }
    }

    // ---- Audio ----------------------------------------------------------------------------------

    /** A music-like signal at time [x] seconds, roughly -1..1. [freq] scales the pitch. */
    fun signal(x: Float, freq: Float = 1f): Float {
        val env = 0.6f + 0.4f * sin(x * 1.7f) * sin(x * 0.63f + 1f)
        return env * (sin(x * 9f * freq) * 0.62f + sin(x * 23f * freq + 1.3f) * 0.25f + sin(x * 41f * freq + 0.4f) * 0.13f)
    }

    /**
     * A scrolling waveform from [x0] to [x1] on [cy]. Column f (0..1) shows the sound played at
     * `t - (1 - f) * span`. [ampAt] (time) scales it, so gaps can be carved where the sound stopped.
     */
    inline fun wave(
        c: Canvas, x0: Float, x1: Float, cy: Float, amp: Float, t: Float, color: Int, width: Float,
        span: Float = 1.2f, freq: Float = 1f, timeScale: Float = 3f, ampAt: (Float) -> Float = { 1f }
    ) {
        path.reset()
        val steps = 160
        var drawing = false
        for (i in 0..steps) {
            val f = i / steps.toFloat()
            val tt = t - (1f - f) * span
            val taper = smooth(0f, 0.05f, f) * smooth(1f, 0.95f, f)
            val y = cy - amp * taper * ampAt(tt) * signal(tt * timeScale, freq)
            val x = x0 + (x1 - x0) * f
            if (!drawing) {
                path.moveTo(x, y)
                drawing = true
            } else {
                path.lineTo(x, y)
            }
        }
        stroke.color = color
        stroke.strokeWidth = width
        c.drawPath(path, stroke)
    }

    /** A speaker with pulsing sound arcs; [level] 0 shows it silent. */
    fun speaker(c: Canvas, x: Float, y: Float, s: Float, t: Float, level: Float, color: Int = INK, arcs: Int = TEAL) {
        EmuKit.glow(c, x, y, s * 0.35f, alpha(arcs, 0.4f), 0.3f + level * 0.7f)
        AudioAppKit.speaker(c, x, y, s, color)
        if (level > 0.02f) AudioAppKit.soundArcs(c, x + s * 0.12f, y, s, arcs, 3, frac(t * 1.1f), level.coerceIn(0f, 1f))
    }

    /** A horizontal load bar with its percentage on the right. */
    fun meter(c: Canvas, l: Float, r: Float, cy: Float, v: Float, color: Int, u: Float, pct: String?) {
        val th = u * 2.6f
        rr(c, l, cy - th, r, cy + th, th, PANEL)
        val x = l + (r - l) * v.coerceIn(0.03f, 1f)
        rr(c, l, cy - th, x, cy + th, th, color)
        rr(c, l + u, cy - th * 0.7f, x - u, cy - th * 0.3f, th * 0.2f, 0x38FFFFFF)
        if (pct != null) label(c, pct, r + u * 2f, cy, u * 6.5f, INK, Paint.Align.LEFT)
    }

    /** "60 FPS"-style readout: green at full speed, amber when a little short, coral when far below. */
    fun fps(c: Canvas, cx: Float, cy: Float, value: Int, u: Float, size: Float = 9f) {
        val color = when {
            value >= 60 -> GREEN
            value >= 50 -> AMBER
            else -> CORAL
        }
        EmuKit.readout(c, cx, cy, EmuKit.num(value), "FPS", color, u, size)
    }

    /** A lightning bolt: compiled, fast. */
    fun bolt(c: Canvas, x: Float, y: Float, s: Float, color: Int) {
        path.reset()
        path.moveTo(x + s * 0.12f, y - s * 0.5f)
        path.lineTo(x - s * 0.28f, y + s * 0.06f)
        path.lineTo(x - s * 0.02f, y + s * 0.06f)
        path.lineTo(x - s * 0.12f, y + s * 0.5f)
        path.lineTo(x + s * 0.3f, y - s * 0.1f)
        path.lineTo(x + s * 0.04f, y - s * 0.1f)
        path.close()
        fill.color = color
        c.drawPath(path, fill)
    }

    /** A triangular warning sign with an exclamation mark. */
    fun warn(c: Canvas, x: Float, y: Float, s: Float, color: Int) {
        EmuKit.glow(c, x, y, s * 0.35f, alpha(color, 0.3f), 0.8f)
        path.reset()
        path.moveTo(x, y - s * 0.5f)
        path.lineTo(x + s * 0.55f, y + s * 0.42f)
        path.lineTo(x - s * 0.55f, y + s * 0.42f)
        path.close()
        fill.color = color
        c.drawPath(path, fill)
        line(c, x, y - s * 0.18f, x, y + s * 0.12f, 0xFF1A1206.toInt(), s * 0.12f)
        dot(c, x, y + s * 0.28f, s * 0.07f, 0xFF1A1206.toInt())
    }

    /** A thin arrow head pointing right at (x, y). */
    fun arrowHead(c: Canvas, x: Float, y: Float, s: Float, color: Int, angle: Float = 0f) {
        c.save()
        c.rotate(angle * 180f / PI.toFloat(), x, y)
        path.reset()
        path.moveTo(x, y)
        path.lineTo(x - s, y - s * 0.6f)
        path.lineTo(x - s, y + s * 0.6f)
        path.close()
        fill.color = color
        c.drawPath(path, fill)
        c.restore()
    }

    /** Pulse 0..1 that peaks shortly after each whole period. */
    fun beat(t: Float, period: Float): Float {
        val p = frac(t / period)
        return (1f - p * 4f).coerceIn(0f, 1f)
    }

    fun absSin(x: Float) = abs(sin(x))

    // ---- The 3DS clamshell -------------------------------------------------------------------------

    val top3ds = RectF()
    val bottom3ds = RectF()
    private val sceneOpts = SceneOptions()

    /**
     * The two 3DS screens as the emulator lays them out in landscape: the 5:3 top screen large on the
     * left, the 4:3 touch screen smaller on the right. The game is drawn at [st] seconds of its own
     * time; the touch screen shows a map whose marker follows the player.
     */
    fun screens3ds(c: Canvas, w: Float, h: Float, scene: MiniScene, st: Float, u: Float, topY: Float = u * 7f, topH: Float = u * 60f) {
        val topW = topH * 5f / 3f
        val botH = topH * 0.74f
        val botW = botH * 4f / 3f
        val gap = u * 4f
        val left = (w - topW - gap - botW) / 2f
        top3ds.set(left, topY, left + topW, topY + topH)
        bottom3ds.set(left + topW + gap, topY + (topH - botH) / 2f, left + topW + gap + botW, topY + (topH + botH) / 2f)
        for (r in arrayOf(top3ds, bottom3ds)) {
            rr(c, r.left - u * 1.2f, r.top - u * 1.2f, r.right + u * 1.2f, r.bottom + u * 1.2f, u * 2.2f, 0xFF0A0F16.toInt())
            rrStroke(c, r.left - u * 1.2f, r.top - u * 1.2f, r.right + u * 1.2f, r.bottom + u * 1.2f, u * 2.2f, 0xFF2C3A4C.toInt(), u * 0.4f)
        }
        c.save()
        c.clipRect(top3ds)
        c.translate(top3ds.left, top3ds.top)
        scene.draw(c, top3ds.width(), top3ds.height(), st, sceneOpts)
        c.restore()
        // Touch screen: a dark map with roads and a marker that follows the game's time.
        val b = bottom3ds
        rr(c, b.left, b.top, b.right, b.bottom, u * 0.6f, 0xFF15283A.toInt())
        val cell = b.height() / 5f
        var gx = b.left + cell * 0.5f
        while (gx < b.right) {
            line(c, gx, b.top, gx, b.bottom, 0x223FD4C2, u * 0.35f)
            gx += cell
        }
        var gy = b.top + cell * 0.5f
        while (gy < b.bottom) {
            line(c, b.left, gy, b.right, gy, 0x223FD4C2, u * 0.35f)
            gy += cell
        }
        val ax = b.left + b.width() * 0.1f
        val ay = b.bottom - b.height() * 0.2f
        val bx = b.left + b.width() * 0.45f
        val by = b.bottom - b.height() * 0.05f
        val cx = b.left + b.width() * 0.3f
        val cy = b.top + b.height() * 0.15f
        val dx = b.right - b.width() * 0.12f
        val dy = b.top + b.height() * 0.25f
        path.reset()
        path.moveTo(ax, ay)
        path.cubicTo(bx, by, cx, cy, dx, dy)
        stroke.color = 0x99FFD36B.toInt()
        stroke.strokeWidth = u * 1.2f
        c.drawPath(path, stroke)
        // The marker rides the road there and back.
        val k0 = frac(st * 0.08f)
        val k = if (k0 < 0.5f) k0 * 2f else 2f - k0 * 2f
        val m = 1f - k
        val mx = m * m * m * ax + 3f * m * m * k * bx + 3f * m * k * k * cx + k * k * k * dx
        val my = m * m * m * ay + 3f * m * m * k * by + 3f * m * k * k * cy + k * k * k * dy
        EmuKit.glow(c, mx, my, u * 1.4f, TEAL)
    }
}
