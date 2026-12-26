// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Canvas
import android.graphics.Paint
import com.sbro.emucored.ui.common.helppreview.Dsk.CPU_C
import com.sbro.emucored.ui.common.helppreview.Dsk.DSP_C
import com.sbro.emucored.ui.common.helppreview.Dsk.GPU_C
import com.sbro.emucored.ui.common.helppreview.Dsk.PANEL
import com.sbro.emucored.ui.common.helppreview.Dsk.dashed
import com.sbro.emucored.ui.common.helppreview.Dsk.frac
import com.sbro.emucored.ui.common.helppreview.Dsk.label
import com.sbro.emucored.ui.common.helppreview.Dsk.line
import com.sbro.emucored.ui.common.helppreview.Dsk.rr
import com.sbro.emucored.ui.common.helppreview.Dsk.rrStroke
import com.sbro.emucored.ui.common.helppreview.Dsk.smooth
import com.sbro.emucored.ui.common.helppreview.EmuKit.AMBER
import com.sbro.emucored.ui.common.helppreview.EmuKit.CORAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.GOLD
import com.sbro.emucored.ui.common.helppreview.EmuKit.GREEN
import com.sbro.emucored.ui.common.helppreview.EmuKit.INK
import com.sbro.emucored.ui.common.helppreview.EmuKit.MUTED
import com.sbro.emucored.ui.common.helppreview.EmuKit.TEAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.alpha
import com.sbro.emucored.ui.common.helppreview.EmuKit.ease
import com.sbro.emucored.ui.common.helppreview.EmuKit.hash
import kotlin.math.abs
import kotlin.math.exp
import kotlin.math.floor
import kotlin.math.sin

/*
 * ECD DSP and audio options: DSP HLE, DSP JIT, DSP thread, audio backend, volume, buffer size,
 * preserve pitch and fill gaps, plus the Wii Remote speaker.
 */

// ---- DSP HLE ---------------------------------------------------------------------------------------

/**
 * The console's audio processor. Off (LLE): the DSP's own microcode is emulated instruction by
 * instruction, a busy swarm around the chip and a heavy CPU load. On (HLE): a native routine does the
 * same job in one step and the load is light. The sound comes out either way.
 */
internal val dsyDspHle = PreviewDrawer { c, w, h, t, hle, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val y = u * 34f
    val cpuX = w * 0.11f
    val dspX = w * 0.5f
    val spX = w * 0.88f
    Dsk.setRoute(cpuX + u * 9f, y, dspX - u * 13f, y)
    Dsk.lane(c, Dsk.routePath(), TEAL, u, 0.7f)
    Dsk.setRoute(dspX + u * 13f, y, spX - u * 9f, y)
    Dsk.lane(c, Dsk.routePath(), DSP_C, u, 0.7f)
    // Commands from the game to the DSP, sound from the DSP to the speaker.
    for (i in 0 until 2) {
        Dsk.setRoute(cpuX + u * 9f, y, dspX - u * 13f, y)
        Dsk.along(frac(t * 0.7f + i * 0.5f))
        EmuKit.glow(c, Dsk.point[0], Dsk.point[1], u * 1.4f, TEAL)
        Dsk.setRoute(dspX + u * 13f, y, spX - u * 9f, y)
        Dsk.along(frac(t * 0.7f + i * 0.5f + 0.25f))
        EmuKit.glow(c, Dsk.point[0], Dsk.point[1], u * 1.4f, DSP_C)
    }
    if (hle) {
        EmuKit.glow(c, dspX, y, u * 9f, alpha(TEAL, 0.5f), 0.6f)
        EmuKit.chip(c, dspX, y, u * 22f, TEAL, "DSP", u)
        Dsk.bolt(c, dspX + u * 13f, y - u * 12f, u * 9f, GOLD)
    } else {
        // Microcode: a swarm of tiny instructions circling the chip.
        for (i in 0 until 22) {
            val a = (t * (1.6f + hash(i) * 1.2f) + i * 0.37f) * 2f * Math.PI.toFloat()
            val r = u * (15f + 5f * hash(i + 40))
            EmuKit.glow(c, dspX + kotlin.math.cos(a) * r, y + sin(a) * r * 0.72f, u * 0.7f, alpha(AMBER, 0.85f), 0.5f)
        }
        EmuKit.chip(c, dspX, y, u * 22f, AMBER, "DSP", u)
    }
    Dsk.tag(c, if (hle) "HLE" else "LLE", dspX, y + u * 21f, u * 5.5f, if (hle) TEAL else AMBER)
    EmuKit.chip(c, cpuX, y, u * 15f, TEAL, "CPU", u)
    Dsk.speaker(c, spX, y, u * 15f, t, 0.8f)
    // Host load.
    val load = if (hle) 0.26f + 0.03f * sin(t * 3f) else 0.74f + 0.05f * sin(t * 4.3f)
    label(c, "CPU", w * 0.26f, u * 84f, u * 5f, MUTED, Paint.Align.RIGHT)
    Dsk.meter(c, w * 0.28f, w * 0.72f, u * 84f, load, if (hle) TEAL else AMBER, u, if (hle) "26%" else "74%")
}

// ---- DSP JIT ---------------------------------------------------------------------------------------

/**
 * For the LLE audio path: the DSP microcode is interpreted line by line (off) and the sound stutters,
 * or recompiled once (on) and the sound flows.
 */
internal val dsyDspJit = PreviewDrawer { c, w, h, t, on, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    Dsk.tag(c, "LLE", u * 14f, u * 10f, u * 5.5f, AMBER)
    val y = u * 38f
    val dspX = w * 0.17f
    EmuKit.chip(c, dspX, y, u * 20f, AMBER, "DSP", u)
    // The microcode strip.
    val l = w * 0.32f
    val r = w * 0.62f
    EmuKit.card(c, l - u * 4f, y - u * 15f, r + u * 4f, y + u * 15f, u)
    if (on) {
        val pulse = 0.75f + 0.25f * sin(t * 6f)
        rr(c, l, y - u * 11f, r, y + u * 11f, u * 2.5f, alpha(TEAL, 0.25f + 0.2f * pulse))
        rrStroke(c, l, y - u * 11f, r, y + u * 11f, u * 2.5f, TEAL, u * 0.6f)
        label(c, "ARM64", (l + r) / 2f, y, u * 6f, INK)
    } else {
        for (i in 0 until 4) {
            val ry = y - u * 9f + i * u * 6f
            val len = (r - l) * (0.5f + 0.5f * hash(i + 9))
            val cur = floor(t * 2.4f).toInt().mod(4) == i
            rr(c, l, ry - u * 1.6f, l + len, ry + u * 1.6f, u * 1.6f, if (cur) AMBER else alpha(INK, 0.28f))
        }
    }
    val ix = w * 0.72f
    if (on) Dsk.bolt(c, ix, y, u * 14f, GOLD) else EmuKit.gear(c, ix, y, u * 6.5f, AMBER, t * 0.15f)
    // The sound: whole, or broken where the interpreter fell behind.
    val stutter: (Float) -> Float = { tt -> if (on) 1f else if (frac(tt * 1.3f) < 0.24f) 0f else 1f }
    val wy = u * 76f
    Dsk.wave(c, w * 0.06f, w * 0.78f, wy, u * 11f, t, if (on) TEAL else alpha(AMBER, 0.95f), u * 0.9f, ampAt = stutter)
    val spX = w * 0.9f
    val silent = !on && frac(t * 1.3f) < 0.24f
    Dsk.speaker(c, spX, wy, u * 13f, t, if (silent) 0f else 0.8f)
    if (!on) {
        // Crackles where the sound cuts in and out (the wave shows 1.2 s of sound).
        val x0 = w * 0.06f
        val x1 = w * 0.78f
        for (i in 1..80) {
            val fa = (i - 1) / 80f
            val fb = i / 80f
            if ((stutter(t - (1f - fa) * 1.2f) == 0f) != (stutter(t - (1f - fb) * 1.2f) == 0f)) {
                val x = x0 + (x1 - x0) * fb
                line(c, x - u, wy - u * 13f, x + u, wy + u * 11f, CORAL, u * 0.8f)
                EmuKit.glow(c, x, wy, u * 2.5f, CORAL, 0.7f)
            }
        }
    }
}

// ---- DSP thread ------------------------------------------------------------------------------------

/**
 * For LLE audio. Off: the DSP work runs inside the CPU thread, so core 1 carries both. On: it moves to
 * its own thread (core 3), core 1 is lighter, and the two meet at sync points (dashed links).
 */
internal val dsyDspThread = PreviewDrawer { c, w, h, t, on, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    Dsk.tag(c, "LLE", u * 14f, u * 9f, u * 5.5f, AMBER)
    val x0 = u * 22f
    val x1 = w - u * 6f
    val laneH = u * 12f
    val y1 = u * 30f
    val y2 = u * 49f
    val y3 = u * 68f
    Dsk.coreLane(c, x0, x1, y1, laneH, "1", u)
    Dsk.coreLane(c, x0, x1, y2, laneH, "2", u)
    Dsk.coreLane(c, x0, x1, y3, laneH, "3", u, if (on) 1f else 0.2f)
    val span = 3.4f
    val now = t * 1.1f
    fun xAt(time: Float) = x1 - (now - time) / span * (x1 - x0)
    val period = if (on) 1f else 1.2f
    var k = floor((now - span) / period) - 1f
    while (k * period <= now) {
        val s = k * period
        val end = xAt(now)
        if (on) {
            Dsk.work(c, x0, end, xAt(s), xAt(s + 0.7f), y1, laneH, CPU_C, "CPU", u)
            Dsk.work(c, x0, end, xAt(s + 0.1f), xAt(s + 0.55f), y3, laneH, DSP_C, "DSP", u)
            // Sync points between the CPU and DSP threads.
            for (sp in floatArrayOf(s + 0.1f, s + 0.55f)) {
                val x = xAt(sp)
                if (x in x0..end) dashed(c, x, y1 + laneH * 0.4f, x, y3 - laneH * 0.4f, alpha(AMBER, 0.55f), u * 0.45f)
            }
        } else {
            Dsk.work(c, x0, end, xAt(s), xAt(s + 0.45f), y1, laneH, CPU_C, "CPU", u)
            Dsk.work(c, x0, end, xAt(s + 0.47f), xAt(s + 0.85f), y1, laneH, DSP_C, "DSP", u)
            Dsk.work(c, x0, end, xAt(s + 0.87f), xAt(s + 1.12f), y1, laneH, CPU_C, null, u)
        }
        Dsk.work(c, x0, end, xAt(s + 0.4f), xAt(s + 0.95f), y2, laneH, GPU_C, "GPU", u)
        k += 1f
    }
    line(c, x1, y1 - laneH * 0.8f, x1, y3 + laneH * 0.8f, alpha(INK, 0.5f), u * 0.5f)
    Dsk.fps(c, w * 0.5f, u * 89f, if (on) 60 else 52, u, 8f)
}

// ---- Audio backend ---------------------------------------------------------------------------------

/** cubeb hands the sound to AAudio; OpenSL ES is the older Android audio path, one step. */
internal val dsyAudioBackend = PreviewDrawer { c, w, h, t, opensl, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val y = u * 36f
    val srcX = w * 0.1f
    val spX = w * 0.9f
    Dsk.setRoute(srcX + u * 9f, y, spX - u * 9f, y)
    Dsk.lane(c, Dsk.routePath(), if (opensl) AMBER else TEAL, u, 0.8f)
    for (i in 0 until 3) {
        Dsk.along(frac(t * 0.55f + i / 3f))
        EmuKit.glow(c, Dsk.point[0], Dsk.point[1], u * 1.5f, if (opensl) AMBER else TEAL)
    }
    fun box(cx: Float, token: String, color: Int) {
        val bw = Dsk.textWidth(token, u * 6.5f) / 2f + u * 5f
        rr(c, cx - bw, y - u * 9f, cx + bw, y + u * 9f, u * 3f, 0xF00B121B.toInt())
        rrStroke(c, cx - bw, y - u * 9f, cx + bw, y + u * 9f, u * 3f, alpha(color, 0.85f), u * 0.6f)
        label(c, token, cx, y, u * 6.5f, color)
    }
    if (opensl) {
        box(w * 0.5f, "OpenSL ES", AMBER)
    } else {
        box(w * 0.36f, "cubeb", TEAL)
        box(w * 0.64f, "AAudio", TEAL)
    }
    EmuKit.chip(c, srcX, y, u * 15f, AMBER, "DSP", u)
    Dsk.speaker(c, spX, y, u * 14f, t, 0.8f)
    Dsk.wave(c, w * 0.08f, w * 0.92f, u * 74f, u * 10f, t, alpha(if (opensl) AMBER else TEAL, 0.9f), u * 0.8f)
}

// ---- Volume ----------------------------------------------------------------------------------------

/** The same music at a low and at a full level: the speaker, the waveform, the meter and the slider. */
internal val dsyVolume = PreviewDrawer { c, w, h, t, more, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val level = if (more) 1f else 0.3f
    val y = u * 38f
    Dsk.speaker(c, w * 0.11f, y, u * 20f, t, level)
    Dsk.wave(c, w * 0.24f, w * 0.78f, y, u * 20f * level, t, TEAL, u * 1f)
    val meterLevel = if (more) 0.86f else 0.3f
    // Level meter.
    val mb = y + u * 16f
    for (i in 0 until 6) {
        val v = meterLevel * (0.35f + 0.65f * abs(sin(t * (2.3f + i * 1.37f) + i * 2.1f)))
        val bh = u * 30f * v
        val col = if (v > 0.93f) CORAL else if (v > 0.68f) AMBER else TEAL
        val x = w * 0.83f + i * u * 4.2f
        rr(c, x, mb - bh, x + u * 2.8f, mb, u, col)
    }
    // Slider.
    val sy = u * 80f
    val sl = w * 0.1f
    val sr = w * 0.72f
    rr(c, sl, sy - u * 1.3f, sr, sy + u * 1.3f, u * 1.3f, Dsk.FAINT)
    val kx = sl + (sr - sl) * level
    rr(c, sl, sy - u * 1.3f, kx, sy + u * 1.3f, u * 1.3f, TEAL)
    EmuKit.glow(c, kx, sy, u * 3f, TEAL)
    Dsk.dot(c, kx, sy, u * 2.6f, INK)
    EmuKit.readout(c, w * 0.85f, sy, if (more) "100" else "30", "%", TEAL, u, 8f)
}

// ---- Audio buffer size -----------------------------------------------------------------------------

/**
 * A short buffer runs dry now and then (red, a crackle) but the sound comes soon after the game makes
 * it; a long buffer stays full and clean, but the sound comes later.
 */
internal val dsyBufferSize = PreviewDrawer { c, w, h, t, large, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val y = u * 34f
    EmuKit.chip(c, w * 0.09f, y, u * 15f, AMBER, "DSP", u)
    val x0 = w * 0.19f
    val cap = if (large) w * 0.52f else w * 0.15f
    val x1 = x0 + cap
    val level = if (large) 0.82f + 0.08f * sin(t * 2.3f) else (0.45f + 0.55f * sin(t * 2.1f)).coerceIn(0f, 1f)
    val dry = level < 0.08f
    rr(c, x0, y - u * 9f, x1, y + u * 9f, u * 4f, PANEL)
    rr(c, x0 + u * 1.5f, y - u * 7f, x0 + u * 1.5f + (cap - u * 3f) * level, y + u * 7f, u * 3f, if (dry) CORAL else TEAL)
    var sx = x0 + u * 9f
    while (sx < x1 - u * 2f) {
        line(c, sx, y - u * 7f, sx, y + u * 7f, 0x55000000, u * 0.5f)
        sx += u * 9f
    }
    rrStroke(c, x0, y - u * 9f, x1, y + u * 9f, u * 4f, 0xFF2D3A4C.toInt(), u * 0.5f)
    val spk = x1 + u * 20f
    Dsk.speaker(c, spk, y, u * 15f, t, if (dry) 0f else 0.8f, color = if (dry) CORAL else INK)
    if (dry) Dsk.warn(c, spk + u * 11f, y - u * 10f, u * 8f, CORAL)
    // The added delay as a ruler.
    val ly = u * 74f
    val lx0 = w * 0.1f
    val lx1 = lx0 + (if (large) 0.6f else 0.12f) * w
    line(c, lx0, ly, lx1, ly, alpha(AMBER, 0.8f), u * 1.3f)
    line(c, lx0, ly - u * 5f, lx0, ly + u * 5f, AMBER, u * 1.1f)
    line(c, lx1, ly - u * 5f, lx1, ly + u * 5f, AMBER, u * 1.1f)
    EmuKit.readout(c, lx1 + u * 19f, ly, if (large) "150" else "30", "ms", AMBER, u, 8f)
}

// ---- Preserve pitch --------------------------------------------------------------------------------

private val SPEED_TEXT = Array(31) { "${it / 10}.${it % 10}×" }

/**
 * The speed drifts between slow and fast. Off, the music's pitch follows it (the note on the staff rises
 * and falls, the waveform squeezes). On, the sound is time-stretched: the note stays on its line.
 */
internal val dsyPreservePitch = PreviewDrawer { c, w, h, t, on, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val speed = 1.05f + 0.5f * sin(t * 0.9f)
    val pitch = if (on) 1f else speed
    val col = if (on) TEAL else AMBER
    EmuKit.readout(c, w * 0.36f, u * 13f, SPEED_TEXT[(speed * 10f + 0.5f).toInt().coerceIn(0, 30)], null, INK, u, 8.5f)
    val cy = u * 56f
    Dsk.wave(c, w * 0.05f, w * 0.68f, cy, u * 18f, t * speed, col, u * 0.9f, span = 0.9f, freq = pitch, timeScale = 2f)
    // The staff.
    val sl = w * 0.75f
    val sr = w * 0.95f
    for (i in 0 until 5) {
        val ly = cy - u * 20f + i * u * 10f
        line(c, sl, ly, sr, ly, alpha(INK, 0.22f), u * 0.5f)
    }
    dashed(c, sl, cy, sr, cy, alpha(TEAL, 0.6f), u * 0.6f)
    val ny = (cy - (pitch - 1f) * u * 40f).coerceIn(cy - u * 24f, cy + u * 24f)
    AudioAppKit.note(c, (sl + sr) / 2f, ny, u * 13f, col)
    if (!on) {
        // How far the pitch moved.
        val ax = sl - u * 3f
        if (abs(ny - cy) > u * 3f) {
            line(c, ax, cy, ax, ny, alpha(AMBER, 0.8f), u * 0.7f)
            Dsk.arrowHead(c, ax, ny, u * 2.4f, AMBER, if (ny < cy) -Math.PI.toFloat() / 2f else Math.PI.toFloat() / 2f)
        }
    }
}

// ---- Fill audio gaps -------------------------------------------------------------------------------

/**
 * The emulation stalls now and then (the speed graph dips). Off, the sound simply stops there: silent
 * gaps with clicks at their edges. On, the gaps are filled with stretched sound, so it keeps flowing.
 */
internal val dsyFillGaps = PreviewDrawer { c, w, h, t, on, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    fun speedAt(time: Float): Float {
        val ph = frac(time / 2.6f)
        return 1f - 0.6f * exp(-((ph - 0.5f) * (ph - 0.5f)) / 0.004f)
    }
    val x0 = w * 0.06f
    val x1 = w * 0.76f
    val span = 2f
    // Speed graph.
    EmuKit.card(c, w * 0.03f, u * 5f, w * 0.97f, u * 33f, u)
    Dsk.path.reset()
    for (i in 0..90) {
        val f = i / 90f
        val v = speedAt(t - (1f - f) * span)
        val x = x0 + (x1 - x0) * f
        val y = u * 12f + (1f - v) * u * 30f
        if (i == 0) Dsk.path.moveTo(x, y) else Dsk.path.lineTo(x, y)
    }
    Dsk.stroke.color = AMBER
    Dsk.stroke.strokeWidth = u * 0.9f
    c.drawPath(Dsk.path, Dsk.stroke)
    val now = speedAt(t)
    EmuKit.readout(c, w * 0.87f, u * 19f, EmuKit.num((now * 100f).toInt()), "%", if (now < 0.9f) CORAL else GREEN, u, 7f)
    // The sound on the same time axis.
    val wy = u * 66f
    val stalled: (Float) -> Boolean = { tt -> speedAt(tt) < 0.85f }
    if (on) {
        Dsk.wave(c, x0, x1, wy, u * 15f, t, TEAL, u * 0.9f, span = span, timeScale = 2f) { tt -> if (stalled(tt)) 0.7f else 1f }
        // The filled stretches, shaded.
        for (i in 0..60) {
            val f = i / 60f
            if (stalled(t - (1f - f) * span)) {
                val x = x0 + (x1 - x0) * f
                rr(c, x - u * 0.7f, wy - u * 19f, x + u * 0.7f, wy + u * 19f, 0f, alpha(TEAL, 0.2f))
            }
        }
    } else {
        Dsk.wave(c, x0, x1, wy, u * 15f, t, alpha(AMBER, 0.95f), u * 0.9f, span = span, timeScale = 2f) { tt -> if (stalled(tt)) 0f else 1f }
        for (i in 1..80) {
            val fa = (i - 1) / 80f
            val fb = i / 80f
            if (stalled(t - (1f - fa) * span) != stalled(t - (1f - fb) * span)) {
                val x = x0 + (x1 - x0) * fb
                line(c, x - u * 1.2f, wy - u * 14f, x + u * 1.2f, wy + u * 12f, CORAL, u * 0.8f)
                EmuKit.glow(c, x, wy, u * 3f, CORAL, 0.7f)
            }
        }
    }
    val quiet = !on && stalled(t)
    Dsk.speaker(c, w * 0.88f, wy, u * 14f, t, if (quiet) 0f else 0.8f)
}

// ---- Wii Remote --------------------------------------------------------------------------------------

/**
 * A Wii Remote standing upright, [top]..[bottom] tall, centred on [cx]. [press] lights one button
 * (0 d-pad, 1 A, 2 B, 3 "1", 4 "2"); [speaker] 0..1 makes the speaker grille glow.
 */
internal fun dsyRemote(c: Canvas, cx: Float, top: Float, bottom: Float, u: Float, press: Int = -1, speaker: Float = 0f, muted: Boolean = false) {
    val len = bottom - top
    val hw = len * 0.115f
    rr(c, cx - hw + u * 0.6f, top + u * 0.8f, cx + hw + u * 0.6f, bottom + u * 0.8f, hw * 0.9f, 0x55000000)
    rr(c, cx - hw, top, cx + hw, bottom, hw * 0.9f, 0xFFE9EDF2.toInt())
    rr(c, cx - hw * 0.8f, top + len * 0.02f, cx + hw * 0.8f, top + len * 0.05f, hw * 0.3f, 0xFFFFFFFF.toInt())
    val ink = 0xFF2B3440.toInt()
    val lit = TEAL
    // D-pad.
    val dy = top + len * 0.15f
    val ds = hw * 0.55f
    val dc = if (press == 0) lit else ink
    rr(c, cx - ds, dy - ds * 0.33f, cx + ds, dy + ds * 0.33f, ds * 0.15f, dc)
    rr(c, cx - ds * 0.33f, dy - ds, cx + ds * 0.33f, dy + ds, ds * 0.15f, dc)
    // A.
    Dsk.dot(c, cx, top + len * 0.3f, hw * 0.42f, if (press == 1) lit else 0xFFB9C2CE.toInt())
    Dsk.dot(c, cx, top + len * 0.3f, hw * 0.32f, if (press == 1) lit else 0xFFD8DEE6.toInt())
    // Minus, home, plus.
    for (k in -1..1) Dsk.dot(c, cx + k * hw * 0.5f, top + len * 0.44f, hw * 0.12f, if (k == 0) 0xFF4E9DFF.toInt() else ink)
    // Speaker grille.
    val gy = top + len * 0.56f
    if (speaker > 0.02f) EmuKit.glow(c, cx, gy, hw * 0.6f, alpha(AMBER, 0.7f), speaker)
    for (r in -1..1) for (k in -1..1) {
        Dsk.dot(c, cx + k * hw * 0.22f, gy + r * hw * 0.22f, hw * 0.07f, if (speaker > 0.3f) Dsk.mix(ink, AMBER, speaker) else ink)
    }
    if (muted) {
        AudioAppKit.cross(c, cx + hw * 1.15f, gy, hw * 0.9f, CORAL, u * 0.9f)
    }
    // 1 and 2.
    for (k in 0..1) {
        val by = top + len * (0.71f + k * 0.1f)
        Dsk.dot(c, cx, by, hw * 0.24f, if (press == 3 + k) lit else 0xFFC9D1DB.toInt())
        label(c, if (k == 0) "1" else "2", cx, by, hw * 0.32f, ink)
    }
    // Player lights.
    for (k in 0 until 4) Dsk.dot(c, cx - hw * 0.45f + k * hw * 0.3f, bottom - len * 0.05f, hw * 0.06f, if (k == 0) 0xFF4E9DFF.toInt() else 0xFFB9C2CE.toInt())
    // B trigger: drawn as a tab on the side when pressed.
    if (press == 2) {
        rr(c, cx + hw * 0.85f, top + len * 0.24f, cx + hw * 1.25f, top + len * 0.36f, hw * 0.15f, lit)
    }
}

/**
 * Wii Remote speaker. A hit in the game sends a sound cue to the remote. On, the remote's speaker plays
 * it (amber arcs at the remote) along with the TV. Off, only the TV sounds; the remote stays silent.
 */
internal val dsyWiiSpeaker = PreviewDrawer { c, w, h, t, on, scene, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    // TV with the game.
    val tl = u * 8f
    val tt = u * 14f
    val tr = w * 0.58f
    val tb = u * 72f
    rr(c, tl - u * 2f, tt - u * 2f, tr + u * 2f, tb + u * 2f, u * 3f, 0xFF0A0F16.toInt())
    c.save()
    c.clipRect(tl, tt, tr, tb)
    c.translate(tl, tt)
    scene.draw(c, tr - tl, tb - tt, t, SceneOptions())
    c.restore()
    rr(c, (tl + tr) / 2f - u * 8f, tb + u * 2f, (tl + tr) / 2f + u * 8f, tb + u * 5f, u, 0xFF0A0F16.toInt())
    val p = frac(t / 2f)
    val cue = Dsk.window(p, 0.02f, 0.06f, 0.3f, 0.5f)
    // TV sound.
    AudioAppKit.soundArcs(c, tr + u * 3f, (tt + tb) / 2f, u * 14f, TEAL, 3, frac(t * 1.1f), 0.7f)
    // The remote.
    val rx = w * 0.84f
    if (on && cue > 0.02f) {
        val k = smooth(0.02f, 0.5f, p)
        for (i in 0 until 3) {
            val r = u * (8f + 14f * frac(k + i / 3f))
            Dsk.stroke.color = alpha(AMBER, cue * (1f - frac(k + i / 3f)))
            Dsk.stroke.strokeWidth = u * 0.9f
            c.drawCircle(rx, u * 52f, r, Dsk.stroke)
        }
    }
    dsyRemote(c, rx, u * 12f, u * 92f, u, press = if (cue > 0.5f) 1 else -1, speaker = if (on) cue else 0f, muted = !on)
}

// ---- Wii controller profile ------------------------------------------------------------------------

/** A Nunchuk: a rounded body with a stick, C and Z, joined to the remote by its cable. */
private fun dsyNunchuk(c: Canvas, cx: Float, cy: Float, s: Float, u: Float, sx: Float, sy: Float, press: Boolean) {
    Dsk.path.reset()
    Dsk.path.moveTo(cx - s * 0.32f, cy - s * 0.25f)
    Dsk.path.cubicTo(cx - s * 0.36f, cy - s * 0.62f, cx + s * 0.36f, cy - s * 0.62f, cx + s * 0.32f, cy - s * 0.25f)
    Dsk.path.cubicTo(cx + s * 0.28f, cy + s * 0.2f, cx + s * 0.12f, cy + s * 0.58f, cx, cy + s * 0.6f)
    Dsk.path.cubicTo(cx - s * 0.12f, cy + s * 0.58f, cx - s * 0.28f, cy + s * 0.2f, cx - s * 0.32f, cy - s * 0.25f)
    Dsk.path.close()
    Dsk.fill.color = 0xFFE9EDF2.toInt()
    c.drawPath(Dsk.path, Dsk.fill)
    Dsk.dot(c, cx, cy - s * 0.3f, s * 0.2f, 0xFFB9C2CE.toInt())
    EmuKit.glow(c, cx + sx * s * 0.08f, cy - s * 0.3f + sy * s * 0.08f, s * 0.12f, TEAL, 0.6f)
    Dsk.dot(c, cx + sx * s * 0.08f, cy - s * 0.3f + sy * s * 0.08f, s * 0.12f, 0xFF2B3440.toInt())
    // C and Z on the front edge.
    rr(c, cx + s * 0.3f, cy - s * 0.42f, cx + s * 0.4f, cy - s * 0.32f, s * 0.04f, if (press) TEAL else 0xFF9AA5B3.toInt())
    rr(c, cx + s * 0.3f, cy - s * 0.28f, cx + s * 0.42f, cy - s * 0.12f, s * 0.04f, 0xFF9AA5B3.toInt())
}

/** A Classic Controller: wide body, d-pad, four face buttons and two sticks. */
private fun dsyClassic(c: Canvas, cx: Float, cy: Float, s: Float, u: Float, t: Float) {
    val hw = s * 0.62f
    val hh = s * 0.3f
    rr(c, cx - hw, cy - hh, cx + hw, cy + hh, hh * 0.7f, 0xFFE9EDF2.toInt())
    rr(c, cx - hw * 0.8f, cy - hh - s * 0.05f, cx - hw * 0.35f, cy - hh + s * 0.04f, s * 0.04f, 0xFFB9C2CE.toInt())
    rr(c, cx + hw * 0.35f, cy - hh - s * 0.05f, cx + hw * 0.8f, cy - hh + s * 0.04f, s * 0.04f, 0xFFB9C2CE.toInt())
    val ink = 0xFF2B3440.toInt()
    val press = floor(t * 2.5f).toInt().mod(4)
    // D-pad.
    val dx = cx - hw * 0.62f
    val dy = cy - hh * 0.25f
    val ds = s * 0.09f
    rr(c, dx - ds, dy - ds * 0.33f, dx + ds, dy + ds * 0.33f, ds * 0.15f, ink)
    rr(c, dx - ds * 0.33f, dy - ds, dx + ds * 0.33f, dy + ds, ds * 0.15f, ink)
    // Face buttons.
    val fx = cx + hw * 0.62f
    val fy = cy - hh * 0.25f
    val off = s * 0.075f
    val pos = floatArrayOf(0f, -off, off, 0f, 0f, off, -off, 0f)
    for (i in 0 until 4) {
        Dsk.dot(c, fx + pos[i * 2], fy + pos[i * 2 + 1], s * 0.042f, if (i == press) TEAL else 0xFFB9C2CE.toInt())
    }
    // Sticks.
    val a = t * 2f
    for (k in 0..1) {
        val sx = cx + (if (k == 0) -1f else 1f) * hw * 0.25f
        val sy = cy + hh * 0.38f
        Dsk.dot(c, sx, sy, s * 0.08f, 0xFFB9C2CE.toInt())
        val mx = sx + sin(a + k * 1.7f) * s * 0.025f
        val my = sy + kotlin.math.cos(a * 1.3f + k) * s * 0.025f
        EmuKit.glow(c, mx, my, s * 0.05f, TEAL, 0.5f)
        Dsk.dot(c, mx, my, s * 0.05f, ink)
    }
}

/**
 * Left: the Wii Remote alone; the game receives its buttons (lit one after another). Right: the
 * attachments that add inputs: the Nunchuk (stick, C, Z) and then the Classic Controller (two sticks,
 * d-pad, four buttons), each plugged into the remote.
 */
internal val dsyWiiMotion = PreviewDrawer { c, w, h, t, tilting, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val turn = if (tilting) sin(t * 1.6f) * 28f else 0f
    // Two quick shakes, then a rest.
    val burst = if (!tilting && frac(t / 1.6f) < 0.45f) sin(t * 26f) * u * 5f else 0f
    // The device in both hands, and the remote doing the same.
    c.save()
    c.translate(w * 0.32f, h * 0.5f + burst)
    c.rotate(turn)
    rr(c, -u * 27f, -u * 15f, u * 27f, u * 15f, u * 4f, 0xFF2B3440.toInt())
    rr(c, -u * 24f, -u * 12f, u * 24f, u * 12f, u * 2f, TEAL)
    c.restore()
    c.save()
    c.translate(w * 0.76f, h * 0.5f + burst)
    c.rotate(turn)
    dsyRemote(c, 0f, -u * 36f, u * 36f, u)
    c.restore()
}

/** N64 controller accessory: a memory card that keeps saves, or a pack whose motor shakes the pad. */
internal val dsyN64Pak = PreviewDrawer { c, w, h, t, rumble, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val on = rumble && frac(t / 1.8f) < 0.55f
    val shift = if (on) sin(t * 48f) * u * 1.6f else 0f
    val cx = w * 0.5f + shift
    rr(c, cx - u * 24f, u * 22f, cx + u * 24f, u * 78f, u * 5f, 0xFF7C8796.toInt())
    rr(c, cx - u * 24f, u * 22f, cx + u * 24f, u * 32f, u * 4f, 0xFF5C6675.toInt())
    if (rumble) {
        Dsk.dot(c, cx, u * 55f, u * 13f, 0xFF2B3440.toInt())
        val angle = if (on) t * 30f else 0.8f
        Dsk.dot(c, cx + kotlin.math.cos(angle) * u * 6f, u * 55f + sin(angle) * u * 6f, u * 5f, AMBER)
    } else {
        // Saves land in the card one after another.
        val filled = floor(frac(t / 4f) * 5f).toInt()
        for (k in 0 until 4) rr(c, cx - u * 17f, u * (39f + k * 9f), cx + u * 17f, u * (45f + k * 9f), u * 1.5f,
            if (k < filled) TEAL else 0xFF2B3440.toInt())
    }
}

internal val dsyWiiProfile = PreviewDrawer { c, w, h, t, attachments, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    if (!attachments) {
        val press = floor(t * 2f).toInt().mod(5)
        dsyRemote(c, w * 0.5f, u * 8f, u * 92f, u, press = press)
        return@PreviewDrawer
    }
    val loop = 6f
    val p = frac(t / loop)
    val classicK = smooth(0.45f, 0.55f, p) * (1f - smooth(0.95f, 1f, p))
    val rx = w * 0.26f
    dsyRemote(c, rx, u * 10f, u * 90f, u, press = if (frac(t) < 0.3f) 1 else -1)
    // Cable from the remote's bottom.
    val bx = rx
    val by = u * 90f
    if (classicK < 0.99f) {
        val a = 1f - classicK
        val nx = w * 0.7f
        val ny = u * 52f
        Dsk.path.reset()
        Dsk.path.moveTo(bx, by)
        Dsk.path.cubicTo(bx, by + u * 8f, nx - u * 20f, ny + u * 40f, nx, ny + u * 18f)
        Dsk.stroke.color = alpha(0xFFD8DEE6.toInt(), a)
        Dsk.stroke.strokeWidth = u * 1.1f
        c.drawPath(Dsk.path, Dsk.stroke)
        c.saveLayerAlpha(0f, 0f, w, h, (a * 255).toInt())
        dsyNunchuk(c, nx, ny, u * 46f, u, sin(t * 2f), kotlin.math.cos(t * 2.6f), frac(t * 0.8f) < 0.3f)
        c.restore()
    }
    if (classicK > 0.01f) {
        val nx = w * 0.68f
        val ny = u * 46f
        Dsk.path.reset()
        Dsk.path.moveTo(bx, by)
        Dsk.path.cubicTo(bx, by + u * 8f, nx - u * 10f, ny + u * 40f, nx, ny + u * 14f)
        Dsk.stroke.color = alpha(0xFFD8DEE6.toInt(), classicK)
        Dsk.stroke.strokeWidth = u * 1.1f
        c.drawPath(Dsk.path, Dsk.stroke)
        c.saveLayerAlpha(0f, 0f, w, h, (classicK * 255).toInt())
        dsyClassic(c, nx, ny, u * 76f, u, t)
        c.restore()
    }
}

// ---- GameCube language -----------------------------------------------------------------------------

/** Word lengths of a menu, roughly as English and German spell it. */
private val MENU_EN = arrayOf(floatArrayOf(0.22f), floatArrayOf(0.16f, 0.2f), floatArrayOf(0.3f), floatArrayOf(0.18f))
private val MENU_DE = arrayOf(floatArrayOf(0.58f), floatArrayOf(0.3f, 0.5f), floatArrayOf(0.82f), floatArrayOf(0.62f))

/**
 * The console reports its language to the game; the game's menu then appears in it. English menus are
 * short words; the German menu, longer ones. The language code rides from the console to the game.
 */
internal val dsyGcLanguage = PreviewDrawer { c, w, h, t, german, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val code = if (german) "DE" else "EN"
    // The console: a small cube with a round disc lid.
    val cx = w * 0.15f
    val cy = u * 56f
    val s = u * 26f
    Dsk.path.reset()
    Dsk.path.moveTo(cx - s / 2f, cy - s * 0.3f)
    Dsk.path.lineTo(cx - s * 0.3f, cy - s * 0.55f)
    Dsk.path.lineTo(cx + s * 0.7f, cy - s * 0.55f)
    Dsk.path.lineTo(cx + s / 2f, cy - s * 0.3f)
    Dsk.path.close()
    Dsk.fill.color = 0xFF3A4A66.toInt()
    c.drawPath(Dsk.path, Dsk.fill)
    Dsk.path.reset()
    Dsk.path.moveTo(cx + s / 2f, cy - s * 0.3f)
    Dsk.path.lineTo(cx + s * 0.7f, cy - s * 0.55f)
    Dsk.path.lineTo(cx + s * 0.7f, cy + s * 0.45f)
    Dsk.path.lineTo(cx + s / 2f, cy + s * 0.7f)
    Dsk.path.close()
    Dsk.fill.color = 0xFF1E2838.toInt()
    c.drawPath(Dsk.path, Dsk.fill)
    rr(c, cx - s / 2f, cy - s * 0.3f, cx + s / 2f, cy + s * 0.7f, u, 0xFF2C3A52.toInt())
    Dsk.rect.set(cx - s * 0.18f, cy - s * 0.5f, cx + s * 0.38f, cy - s * 0.36f)
    Dsk.fill.color = 0xFF22304A.toInt()
    c.drawOval(Dsk.rect, Dsk.fill)
    Dsk.dot(c, cx - s * 0.3f, cy + s * 0.5f, u * 1.2f, GREEN)
    // The menu screen.
    val l = w * 0.42f
    val r = w * 0.95f
    val top = u * 10f
    val bot = u * 90f
    rr(c, l, top, r, bot, u * 3f, 0xFF101A28.toInt())
    rrStroke(c, l, top, r, bot, u * 3f, 0xFF2C3A4C.toInt(), u * 0.5f)
    Dsk.tag(c, code, r - u * 9f, top + u * 8f, u * 5.5f, TEAL, filled = true)
    val menu = if (german) MENU_DE else MENU_EN
    val mw = r - l - u * 12f
    // Title.
    rr(c, l + u * 6f, top + u * 5f, l + u * 6f + mw * (if (german) 0.55f else 0.42f), top + u * 11f, u * 3f, alpha(AMBER, 0.9f))
    val sel = floor(t / 0.9f).toInt().mod(menu.size)
    for (i in menu.indices) {
        val ry = top + u * 25f + i * u * 14f
        if (i == sel) {
            rr(c, l + u * 3f, ry - u * 5.5f, r - u * 3f, ry + u * 5.5f, u * 2.5f, alpha(TEAL, 0.16f))
            Dsk.arrowHead(c, l + u * 6.5f, ry, u * 2.4f, TEAL)
        }
        var x = l + u * 9f
        for (word in menu[i]) {
            val ww = mw * word * 0.9f
            if (x + ww > r - u * 4f) break
            rr(c, x, ry - u * 1.8f, x + ww, ry + u * 1.8f, u * 1.8f, if (i == sel) INK else alpha(INK, 0.45f))
            x += ww + u * 3f
        }
    }
    // The language code travelling from the console to the game.
    val p = frac(t / 2.4f)
    if (p < 0.5f) {
        val k = ease(p / 0.5f)
        val x = cx + s * 0.7f + (l - cx - s * 0.7f) * k
        val y = cy - s * 0.2f - kotlin.math.sin(k * Math.PI.toFloat()) * u * 18f
        Dsk.tag(c, code, x, y, u * 5f, TEAL)
    }
}
