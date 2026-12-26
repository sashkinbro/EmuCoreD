// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Canvas
import android.graphics.Paint
import com.sbro.emucored.ui.common.helppreview.EmuKit.AMBER
import com.sbro.emucored.ui.common.helppreview.EmuKit.BLUE
import com.sbro.emucored.ui.common.helppreview.EmuKit.CORAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.INK
import com.sbro.emucored.ui.common.helppreview.EmuKit.MUTED
import com.sbro.emucored.ui.common.helppreview.EmuKit.SURFACE_HI
import com.sbro.emucored.ui.common.helppreview.EmuKit.TEAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.alpha
import com.sbro.emucored.ui.common.helppreview.EmuKit.fill
import com.sbro.emucored.ui.common.helppreview.EmuKit.path
import com.sbro.emucored.ui.common.helppreview.EmuKit.rect
import com.sbro.emucored.ui.common.helppreview.EmuKit.sideX
import com.sbro.emucored.ui.common.helppreview.EmuKit.stroke
import com.sbro.emucored.ui.common.helppreview.RetroKit.frac
import kotlin.math.PI
import kotlin.math.exp
import kotlin.math.floor
import kotlin.math.sin

// Sound chips and console audio (SNES DSP, Game Boy APU), sound on/off, and two GBA core behaviours
// (idle loops and opposing d-pad directions).

private const val TAU = (2.0 * PI).toFloat()

/** An oscilloscope card with a grid and a zero line; returns nothing, sets [rect] to the plot area. */
private fun scope(c: Canvas, l: Float, t: Float, r: Float, b: Float, u: Float) {
    EmuKit.card(c, l, t, r, b, u)
    stroke.strokeWidth = u * 0.3f
    stroke.color = 0x14FFFFFF
    for (i in 1 until 8) {
        val x = l + (r - l) * i / 8f
        c.drawLine(x, t + u, x, b - u, stroke)
    }
    for (i in 1 until 4) {
        val y = t + (b - t) * i / 4f
        c.drawLine(l + u, y, r - u, y, stroke)
    }
    stroke.color = 0x55FFFFFF
    stroke.strokeWidth = u * 0.5f
    c.drawLine(l + u, (t + b) / 2f, r - u, (t + b) / 2f, stroke)
}

/** Draws [f] (x in 0..1 -> -1..1) as a trace in the box. */
private inline fun trace(c: Canvas, l: Float, t: Float, r: Float, b: Float, color: Int, width: Float, steps: Int = 160, f: (Float) -> Float) {
    path.reset()
    val cy = (t + b) / 2f
    val amp = (b - t) * 0.42f
    for (i in 0..steps) {
        val x = i / steps.toFloat()
        val y = cy - f(x).coerceIn(-1.15f, 1.15f) * amp
        val px = l + (r - l) * x
        if (i == 0) path.moveTo(px, y) else path.lineTo(px, y)
    }
    stroke.color = color
    stroke.strokeWidth = width
    c.drawPath(path, stroke)
}

// ---------------------------------------------------------------------------------------------------
// Sound on/off over the game picture.
// ---------------------------------------------------------------------------------------------------

/** Off: the speaker is crossed out and the level line lies flat. On: sound arcs pulse and the waveform moves. */
internal val retroAudioEnabled = PreviewDrawer { c, w, h, t, after, scene, _ ->
    val u = h / 100f
    scene.draw(c, w, h, t, SceneOptions())
    val cx = sideX(w, after)
    val cy = u * 38f
    val hw = u * 24f
    EmuKit.card(c, cx - hw, cy - u * 9f, cx + hw, cy + u * 9f, u)
    val sx = cx - hw + u * 9f
    val color = if (after) TEAL else MUTED
    AudioAppKit.speaker(c, sx, cy, u * 11f, color)
    if (after) AudioAppKit.soundArcs(c, sx + u * 2f, cy, u * 11f, TEAL, 3, frac(t * 1.2f))
    else AudioAppKit.cross(c, sx + u * 6.5f, cy, u * 5.5f, CORAL, u * 1f)
    val l = cx - hw + u * 20f
    val r = cx + hw - u * 3f
    if (after) {
        trace(c, l, cy - u * 6f, r, cy + u * 6f, TEAL, u * 0.9f, 80) { x ->
            sin((x * 3f + t * 1.5f) * TAU) * 0.6f * (0.6f + 0.4f * sin(t * 3f + x * 9f))
        }
    } else {
        stroke.color = alpha(MUTED, 0.8f)
        stroke.strokeWidth = u * 0.9f
        c.drawLine(l, cy, r, cy, stroke)
    }
}

// ---------------------------------------------------------------------------------------------------
// SNES DSP: fast path, interpolation, echo buffer.
// ---------------------------------------------------------------------------------------------------

/**
 * The DSP chip, its eight voices as level bars, and the mixed output with a beat grid. Off (accurate), every
 * note starts exactly on its tick at a higher load; on (fast), the load drops and onsets can land slightly off.
 */
internal val retroDspFast = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    EmuKit.chip(c, w * 0.12f, h * 0.3f, u * 16f, if (after) TEAL else BLUE, "DSP", u)
    // Eight voice meters.
    val l = w * 0.26f
    val r = w * 0.95f
    EmuKit.card(c, l, u * 8f, r, u * 50f, u)
    val bw = (r - l - u * 6f) / 8f
    for (i in 0 until 8) {
        val beat = frac(t * 1.1f + i * 0.37f)
        val env = exp(-beat * 3.2f) * (0.45f + 0.55f * RetroKit.hash2(i, floor(t * 1.1f + i * 0.37f).toInt()))
        val bh = (u * 36f) * env.coerceIn(0.05f, 1f)
        val x = l + u * 3f + i * bw
        rect.set(x + u * 0.8f, u * 47f - bh, x + bw - u * 0.8f, u * 47f)
        fill.style = Paint.Style.FILL
        fill.color = MiniScene.mix(TEAL, AMBER, env * 0.6f)
        c.drawRoundRect(rect, u * 0.6f, u * 0.6f, fill)
    }
    // Output with tick marks; onsets marked on it.
    val ol = w * 0.06f
    val or = w * 0.94f
    val ot = u * 56f
    val ob = u * 76f
    scope(c, ol, ot, or, ob, u)
    val scroll = frac(t * 0.25f)
    trace(c, ol + u, ot + u, or - u, ob - u, alpha(INK, 0.85f), u * 0.6f, 200) { x ->
        val ph = x + scroll
        val beat = frac(ph * 6f)
        sin(ph * 90f) * exp(-beat * 4f) * 0.9f
    }
    for (k in 0..6) {
        val bx = frac(k / 6f - scroll + 1f)
        var x = ol + u + (or - ol - u * 2f) * bx
        stroke.color = 0x33FFFFFF
        stroke.strokeWidth = u * 0.4f
        c.drawLine(x, ot, x, ob, stroke)
        if (after) x += u * (1.6f * sin(k * 2.3f + 1f))
        fill.color = if (after) AMBER else TEAL
        c.drawCircle(x, ob + u * 3f, u * 1.2f, fill)
    }
    RetroKit.load(c, w * 0.5f, u * 91f, u, (if (after) 0.24f else 0.48f) + 0.02f * sin(t * 5f), after)
}

/** Sample points of a bright instrument wave, for the interpolation preview. */
private val SAMPLES = floatArrayOf(0f, 0.85f, 0.35f, -0.6f, -0.15f, 0.9f, -0.2f, -0.85f, 0.4f, 0.7f, -0.5f, 0.1f, 0.8f, -0.7f, -0.25f, 0.55f)

private fun sample(i: Int): Float = SAMPLES[((i % SAMPLES.size) + SAMPLES.size) % SAMPLES.size]

/** Gaussian-like smoothing between samples (soft, rounded), or a cubic curve through them (crisp). */
private fun interp(x: Float, cubic: Boolean): Float {
    val i = floor(x).toInt()
    val f = x - i
    if (cubic) {
        val p0 = sample(i - 1); val p1 = sample(i); val p2 = sample(i + 1); val p3 = sample(i + 2)
        return p1 + 0.5f * f * (p2 - p0 + f * (2f * p0 - 5f * p1 + 4f * p2 - p3 + f * (3f * (p1 - p2) + p3 - p0)))
    }
    // Wide bell weights over four samples: smooth, and the peaks don't reach the points.
    var s = 0f
    var wsum = 0f
    for (k in -1..2) {
        val d = k - f
        val wgt = exp(-d * d / 0.9f)
        s += sample(i + k) * wgt
        wsum += wgt
    }
    return s / wsum
}

/**
 * The same sample points (dots) joined by the DSP's interpolation. Off: the original Gaussian curve rounds
 * the peaks and dulls the highs; on: the cubic curve passes through every point and keeps more treble, as
 * the spectrum bars below show.
 */
internal val retroDspCubic = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val l = w * 0.06f
    val r = w * 0.94f
    val top = u * 7f
    val bot = u * 62f
    scope(c, l, top, r, bot, u)
    val shown = 9f
    val off = t * 1.2f
    val color = if (after) TEAL else BLUE
    c.save()
    c.clipRect(l + u, top + u, r - u, bot - u)
    trace(c, l + u, top + u, r - u, bot - u, color, u * 1f, 180) { x -> interp(x * shown + off, after) }
    val first = floor(off).toInt()
    for (k in first..first + shown.toInt() + 1) {
        val x = (k - off) / shown
        val px = l + u + (r - l - u * 2f) * x
        val py = (top + bot) / 2f - sample(k) * (bot - top - u * 2f) * 0.42f
        fill.style = Paint.Style.FILL
        fill.color = INK
        c.drawCircle(px, py, u * 1.3f, fill)
    }
    c.restore()
    // Spectrum: lows equal, highs stronger with cubic.
    val n = 12
    val sl = w * 0.12f
    val sr = w * 0.88f
    val sb = u * 92f
    val bw = (sr - sl) / n
    for (i in 0 until n) {
        val k = i / (n - 1f)
        val roll = if (after) 1f - 0.35f * k else 1f - 0.85f * k
        val v = (0.35f + 0.6f * roll * (0.75f + 0.25f * sin(t * 4f + i * 1.3f))).coerceIn(0.05f, 1f)
        rect.set(sl + i * bw + u * 0.6f, sb - v * u * 22f, sl + (i + 1) * bw - u * 0.6f, sb)
        fill.color = alpha(color, 0.45f + 0.5f * v)
        c.drawRoundRect(rect, u * 0.5f, u * 0.5f, fill)
    }
}

/**
 * The SNES audio RAM: program, instrument samples and an echo buffer that a ROM hack placed over the last
 * samples. The echo write head sweeps its area. Off, its writes land on those samples, which break up (and
 * the played sound glitches); on, they go to a separate shadow buffer below and the samples stay clean.
 */
internal val retroEchoShadow = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val l = w * 0.16f
    val r = w * 0.94f
    val y = u * 22f
    val bh = u * 12f
    fun xOf(k: Float) = l + (r - l) * k
    EmuKit.label(c, "ARAM", w * 0.085f, y, u * 5.6f, MUTED)
    fill.style = Paint.Style.FILL
    rect.set(xOf(0f), y - bh / 2f, xOf(1f), y + bh / 2f)
    fill.color = SURFACE_HI
    c.drawRoundRect(rect, u, u, fill)
    // Program.
    rect.set(xOf(0f) + u * 0.5f, y - bh / 2f + u * 0.5f, xOf(0.22f), y + bh / 2f - u * 0.5f)
    fill.color = alpha(BLUE, 0.8f)
    c.drawRoundRect(rect, u, u, fill)
    // Samples, the last ones under the echo area.
    val head = frac(t * 0.3f)
    val echoL = 0.6f
    for (i in 0 until 6) {
        val a = 0.24f + i * 0.075f
        val b = a + 0.065f
        rect.set(xOf(a), y - bh / 2f + u * 0.5f, xOf(b), y + bh / 2f - u * 0.5f)
        fill.color = alpha(TEAL, 0.8f)
        c.drawRoundRect(rect, u * 0.6f, u * 0.6f, fill)
        if (!after && b > echoL) {
            // Corruption creeps in behind the head.
            val reach = echoL + (1f - echoL) * head
            val cells = 6
            for (k in 0 until cells) {
                val cx = a + (b - a) * (k + 0.5f) / cells
                if (cx < reach || head > 0.9f) {
                    for (j in 0 until 3) {
                        val yy = y - bh / 2f + u + j * (bh - u * 2f) / 3f
                        if (RetroKit.hash2(i * 10 + k, j + floor(t * 6f).toInt()) < 0.6f) {
                            fill.color = CORAL
                            c.drawRect(xOf(cx) - u * 0.7f, yy, xOf(cx) + u * 0.7f, yy + u * 2.2f, fill)
                        }
                    }
                }
            }
        }
    }
    // Echo area outline (and on the shadow side, its separate copy below).
    stroke.color = AMBER
    stroke.strokeWidth = u * 0.6f
    stroke.pathEffect = echoDash
    rect.set(xOf(echoL), y - bh / 2f - u, xOf(1f), y + bh / 2f + u)
    if (!after) c.drawRoundRect(rect, u, u, stroke)
    val hx = xOf(echoL + (1f - echoL) * head)
    if (after) {
        val sy = u * 44f
        rect.set(xOf(echoL), sy - bh / 2f, xOf(1f), sy + bh / 2f)
        c.drawRoundRect(rect, u, u, stroke)
        stroke.pathEffect = null
        fill.color = alpha(AMBER, 0.3f)
        rect.set(xOf(echoL) + u * 0.5f, sy - bh / 2f + u * 0.5f, hx, sy + bh / 2f - u * 0.5f)
        c.drawRoundRect(rect, u * 0.6f, u * 0.6f, fill)
        GfxIcons.arrow(c, hx, y + bh / 2f + u * 2f, hx, sy - bh / 2f - u * 1.5f, u * 0.8f, AMBER)
    } else {
        stroke.pathEffect = null
        GfxIcons.arrow(c, hx, y - bh - u * 6f, hx, y - bh / 2f - u * 1.5f, u * 0.8f, AMBER)
    }
    // What plays.
    val pl = w * 0.06f
    val pr = w * 0.94f
    val pt = u * 58f
    val pb = u * 92f
    scope(c, pl, pt, pr, pb, u)
    val glitchy = !after
    trace(c, pl + u, pt + u, pr - u, pb - u, if (glitchy) CORAL else TEAL, u * 0.8f, 220) { x ->
        val base = sin((x * 7f + t * 0.8f) * TAU) * 0.55f * exp(-frac(x * 2f + t * 0.4f) * 1.8f)
        if (glitchy && frac(x * 5f + t * 0.7f) < 0.12f) base + (RetroKit.hash2((x * 220).toInt(), floor(t * 12f).toInt()) - 0.5f) * 1.8f else base
    }
}

private val echoDash = android.graphics.DashPathEffect(floatArrayOf(8f, 5f), 0f)

// ---------------------------------------------------------------------------------------------------
// Game Boy audio: high-pass filter and interference noise.
// ---------------------------------------------------------------------------------------------------

/**
 * A Game Boy square wave on a scope. Disabled: the whole wave sits above the zero line (a DC offset).
 * Hardware accurate: it is centred and each flat part sags back toward zero, like the console's capacitor.
 */
internal val retroHighpass = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val l = w * 0.1f
    val r = w * 0.94f
    val top = u * 10f
    val bot = u * 90f
    scope(c, l, top, r, bot, u)
    EmuKit.label(c, "0", w * 0.055f, (top + bot) / 2f, u * 6.5f, MUTED)
    val scroll = t * 0.22f
    c.save()
    c.clipRect(l + u, top + u, r - u, bot - u)
    trace(c, l + u, top + u, r - u, bot - u, if (after) TEAL else AMBER, u * 1.1f, 320) { x ->
        val ph = (x + scroll) * 4f
        val f = frac(ph)
        val high = f < 0.5f
        if (after) {
            val dt = if (high) f else f - 0.5f
            (if (high) 1f else -1f) * 0.85f * exp(-dt * 3.2f)
        } else {
            if (high) 0.95f else 0.15f
        }
    }
    c.restore()
}

/** A handheld's speaker grille: slanted slots on a rounded corner of the case. */
private fun grille(c: Canvas, cx: Float, cy: Float, s: Float, u: Float, shake: Float) {
    fill.style = Paint.Style.FILL
    fill.color = 0xFF3A3F4A.toInt()
    rect.set(cx - s, cy - s, cx + s, cy + s)
    c.drawRoundRect(rect, s * 0.25f, s * 0.25f, fill)
    stroke.color = 0xFF14171D.toInt()
    stroke.strokeWidth = s * 0.1f
    for (i in 0 until 6) {
        val o = -s * 0.62f + i * s * 0.25f
        c.drawLine(cx + o - s * 0.18f + shake, cy + s * 0.45f, cx + o + s * 0.22f + shake, cy - s * 0.45f, stroke)
    }
}

/**
 * The speaker and its output. Less: a clean square-wave tune. More: the same tune with a buzzing layer of
 * hardware noise riding on it.
 */
internal val retroInterference = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val noise = if (after) 0.42f else 0.04f
    val shake = if (after) (RetroKit.hash2(floor(t * 30f).toInt(), 1) - 0.5f) * u * 1.2f else 0f
    grille(c, w * 0.17f, h * 0.5f, u * 17f, u, shake)
    val l = w * 0.34f
    val r = w * 0.95f
    val top = u * 16f
    val bot = u * 84f
    scope(c, l, top, r, bot, u)
    val fr = floor(t * 24f).toInt()
    c.save()
    c.clipRect(l + u, top + u, r - u, bot - u)
    trace(c, l + u, top + u, r - u, bot - u, if (after) AMBER else TEAL, u * 0.9f, 260) { x ->
        val note = floor((x + t * 0.3f) * 3f).toInt()
        val freq = 6f + (note % 3) * 2f
        val sq = if (frac((x + t * 0.3f) * freq) < 0.5f) 0.6f else -0.6f
        val buzz = (RetroKit.hash2((x * 260).toInt(), fr) - 0.5f) * 2f * noise + sin(x * 140f + t * 40f) * noise * 0.5f
        sq + buzz
    }
    c.restore()
}

// ---------------------------------------------------------------------------------------------------
// GBA: idle loops and opposing directions.
// ---------------------------------------------------------------------------------------------------

private val IDLE_CODE = arrayOf("ldrh r0, [r1]", "cmp r0, #0", "beq wait")

/**
 * A game waiting for the next frame in a three-instruction loop. Ignore: the loop is emulated round and
 * round (the frame's idle part is busy, high load). Detect: the loop is recognised and skipped to the next
 * interrupt (idle part free, lower load).
 */
internal val retroIdleLoop = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    // Code card.
    val l = w * 0.05f
    val r = w * 0.66f
    val top = u * 8f
    val bot = u * 56f
    EmuKit.card(c, l, top, r, bot, u)
    val lineH = (bot - top - u * 8f) / 3f
    val active = (t * 9f).toInt() % 3
    for (i in 0 until 3) {
        val y = top + u * 4f + lineH * (i + 0.5f)
        val hot = !after && i == active
        if (hot) {
            rect.set(l + u * 8f, y - lineH * 0.42f, r - u * 2f, y + lineH * 0.42f)
            fill.style = Paint.Style.FILL
            fill.color = alpha(AMBER, 0.22f)
            c.drawRoundRect(rect, u, u, fill)
        }
        EmuKit.label(c, IDLE_CODE[i], l + u * 10f, y, u * 7f, if (after) alpha(INK, 0.45f) else INK, Paint.Align.LEFT)
    }
    // The loop marker at the left edge.
    val lx = l + u * 4.5f
    if (after) {
        stroke.color = TEAL
        stroke.strokeWidth = u * 0.8f
        c.drawLine(lx, top + u * 6f, lx, bot - u * 6f, stroke)
        c.drawLine(lx, top + u * 6f, lx + u * 2f, top + u * 6f, stroke)
        c.drawLine(lx, bot - u * 6f, lx + u * 2f, bot - u * 6f, stroke)
    } else {
        EmuKit.loopArrow(c, lx, (top + bot) / 2f, u * 3f, AMBER, t * 2.4f, u)
    }
    // Load on the right.
    RetroKit.load(c, (r + w) / 2f, u * 34f, u, (if (after) 0.4f else 0.9f) + 0.02f * sin(t * 6f), after)
    // The frame: work, then waiting for the interrupt.
    val fl = w * 0.08f
    val fr = w * 0.92f
    val fy = u * 74f
    val fh = u * 10f
    val work = 0.42f
    fun xOf(k: Float) = fl + (fr - fl) * k
    fill.style = Paint.Style.FILL
    rect.set(xOf(0f), fy - fh / 2f, xOf(work) - u * 0.5f, fy + fh / 2f)
    fill.color = alpha(BLUE, 0.85f)
    c.drawRoundRect(rect, u, u, fill)
    rect.set(xOf(work) + u * 0.5f, fy - fh / 2f, xOf(1f), fy + fh / 2f)
    fill.color = SURFACE_HI
    c.drawRoundRect(rect, u, u, fill)
    if (!after) {
        // Busy spinning: dense stripes march through the idle part.
        c.save()
        c.clipRect(rect)
        stroke.color = alpha(AMBER, 0.75f)
        stroke.strokeWidth = u * 0.8f
        val step = u * 2.4f
        var x = rect.left - fh + frac(t * 3f) * step
        while (x < rect.right) {
            c.drawLine(x, fy + fh / 2f, x + fh, fy - fh / 2f, stroke)
            x += step
        }
        c.restore()
    } else {
        EmuKit.fastForward(c, (xOf(work) + xOf(1f)) / 2f, fy, u * 3f, alpha(TEAL, 0.9f))
    }
    EmuKit.label(c, "IRQ", xOf(1f), fy + fh / 2f + u * 6.5f, u * 6f, MUTED, Paint.Align.RIGHT)
    // The playhead.
    val ph = frac(t * 0.4f)
    val px = xOf(ph)
    stroke.color = INK
    stroke.strokeWidth = u * 0.7f
    c.drawLine(px, fy - fh / 2f - u * 2f, px, fy + fh / 2f + u * 2f, stroke)
}

/** A plain d-pad; [leftOn] / [rightOn] light those arms. */
private fun dpad(c: Canvas, cx: Float, cy: Float, s: Float, leftOn: Boolean, rightOn: Boolean, u: Float) {
    val a = s * 0.34f
    fill.style = Paint.Style.FILL
    fill.color = 0xFF2A303B.toInt()
    rect.set(cx - s, cy - a, cx + s, cy + a)
    c.drawRoundRect(rect, u * 1.5f, u * 1.5f, fill)
    rect.set(cx - a, cy - s, cx + a, cy + s)
    c.drawRoundRect(rect, u * 1.5f, u * 1.5f, fill)
    fun arm(dir: Int, on: Boolean) {
        val x = cx + dir * s * 0.62f
        if (on) EmuKit.glow(c, x, cy, a * 0.7f, alpha(TEAL, 0.6f))
        fill.color = if (on) TEAL else 0xFF4A5262.toInt()
        path.reset()
        path.moveTo(x + dir * a * 0.45f, cy)
        path.lineTo(x - dir * a * 0.3f, cy - a * 0.5f)
        path.lineTo(x - dir * a * 0.3f, cy + a * 0.5f)
        path.close()
        c.drawPath(path, fill)
    }
    arm(-1, leftOn)
    arm(1, rightOn)
    fill.color = 0xFF4A5262.toInt()
    c.drawCircle(cx, cy - s * 0.62f, a * 0.25f, fill)
    c.drawCircle(cx, cy + s * 0.62f, a * 0.25f, fill)
}

/** A small arrow pill, pointing left or right. */
private fun dirPill(c: Canvas, cx: Float, cy: Float, u: Float, dir: Int, color: Int) {
    EmuKit.card(c, cx - u * 7f, cy - u * 5f, cx + u * 7f, cy + u * 5f, u, alpha(color, 0.6f))
    GfxIcons.arrow(c, cx - dir * u * 3.5f, cy, cx + dir * u * 3.5f, cy, u * 1f, color)
}

/**
 * Both left and right are held on the d-pad. Off: the opposite pair is filtered, only one direction reaches
 * the game and the hero walks normally. On: both reach it and the hero jitters back and forth, glitching.
 */
internal val retroOpposing = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val held = frac(t / 3f) > 0.2f
    dpad(c, w * 0.15f, h * 0.5f, u * 20f, held, held, u)
    val px = w * 0.39f
    val leftPass = after && held
    val rightPass = held
    dirPill(c, px, h * 0.36f, u, -1, if (leftPass) TEAL else if (held) CORAL else MUTED)
    dirPill(c, px, h * 0.64f, u, 1, if (rightPass) TEAL else MUTED)
    if (held && !after) AudioAppKit.cross(c, px + u * 10f, h * 0.36f, u * 5f, CORAL, u * 0.9f)
    // The game.
    val f = RetroKit.frame(if (after) "opB" else "opA", 64, 48)
    val look = RetroLooks.GBA
    val pal = RetroKit.heroPal(look)
    f.clear(look[Role.SKY_LOW])
    f.rect(0, 0, 64, 14, RetroKit.mix(look[Role.SKY_TOP], look[Role.SKY_LOW], 0.5f))
    f.rect(0, 38, 64, 10, look[Role.DIRT])
    f.rect(0, 38, 64, 2, look[Role.GRASS])
    for (b in 0 until 3) RetroKit.ledgeBlock(f, 40 + b * 8, 24, look)
    val fr = floor(t * 15f).toInt()
    if (!held) {
        f.sprite(Sprites.HERO_A, 26, 24, pal)
    } else if (!after) {
        val x = 10 + ((t * 10f) % 40f).toInt()
        f.sprite(if (fr % 4 < 2) Sprites.HERO_A else Sprites.HERO_B, x, 24, pal)
    } else {
        // Both directions at once: the hero flips every frame and tears into two half-drawn copies.
        val flip = fr % 2 == 0
        val ghost = RetroKit.frame("opG", 64, 48)
        ghost.copyFrom(f)
        ghost.sprite(Sprites.HERO_B, 23, 24, pal, !flip)
        f.sprite(Sprites.HERO_B, 29, 24, pal, flip)
        for (i in f.px.indices) if ((i / 64) % 2 == 0) f.px[i] = RetroKit.mix(f.px[i], ghost.px[i], 0.5f)
    }
    RetroKit.fit(RetroKit.rect, w * 0.47f, h, 4f / 3f, 0.9f)
    RetroKit.rect.offset(w * 0.52f, 0f)
    f.drawTo(c, RetroKit.rect)
    stroke.color = 0x40FFFFFF
    stroke.strokeWidth = u * 0.5f
    c.drawRect(RetroKit.rect, stroke)
    if (held && after) EmuKit.badge(c, RetroKit.rect.right - u * 4f, RetroKit.rect.top + u * 4f, u * 4f, false, u)
}
