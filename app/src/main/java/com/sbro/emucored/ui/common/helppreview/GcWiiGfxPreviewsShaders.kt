// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Canvas
import com.sbro.emucored.ui.common.helppreview.EmuKit.AMBER
import com.sbro.emucored.ui.common.helppreview.EmuKit.CORAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.INK
import com.sbro.emucored.ui.common.helppreview.EmuKit.MUTED
import com.sbro.emucored.ui.common.helppreview.EmuKit.TEAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.alpha
import com.sbro.emucored.ui.common.helppreview.EmuKit.fill
import com.sbro.emucored.ui.common.helppreview.EmuKit.stroke
import com.sbro.emucored.ui.common.helppreview.GfxKit.PLAIN
import kotlin.math.floor
import kotlin.math.min
import kotlin.math.sin

// Shader compilation and loading: stutter when a new effect needs a shader, ubershaders, the shader cache
// across launches, compiling before the game starts, and preloading a texture pack.

/** A clock that stops during each hitch: [starts] are hitch times inside a [cycle], each [dur] seconds long. */
private fun heldTime(t: Float, cycle: Float, starts: FloatArray, dur: Float): Float {
    val n = floor(t / cycle)
    val p = t - n * cycle
    var lost = 0f
    for (s in starts) {
        if (p > s) lost += min(p - s, dur)
    }
    return n * (cycle - starts.size * dur) + p - lost
}

private fun inHitch(p: Float, starts: FloatArray, dur: Float): Boolean {
    for (s in starts) if (p >= s && p < s + dur) return true
    return false
}

/* ---------------------------------------------------------------- shader compilation */

private const val SC_CYCLE = 3.4f
private const val SC_NEW = 1.1f
private const val SC_HITCH = 0.5f
private val SC_STARTS = floatArrayOf(SC_NEW)

private val specializedTimes = FrameTimes { time ->
    val p = Dg.frac(time / SC_CYCLE) * SC_CYCLE
    if (p >= SC_NEW && p < SC_NEW + SC_HITCH) 68f else 16.7f + 0.8f * sin(time * 9f)
}
private val hybridTimes = FrameTimes { time -> 17.4f + 1.2f * sin(time * 7f) + 0.6f * sin(time * 13f) }

/**
 * Shader compilation: a new effect appears. Specialized compiles its shader first, so the picture freezes
 * (gear, frame-time spike) and the effect pops in late; Hybrid ubershaders draw it at once with no hitch, at the
 * price of more GPU load.
 */
internal val dgShaderCompilation = PreviewDrawer { c, w, h, t, after, scene, _ ->
    val u = Dg.u(h)
    val p = Dg.frac(t / SC_CYCLE) * SC_CYCLE
    val sceneT = if (after) t else heldTime(t, SC_CYCLE, SC_STARTS, SC_HITCH)
    scene.draw(c, w, h, sceneT, PLAIN)
    val effectStart = if (after) SC_NEW else SC_NEW + SC_HITCH
    dgBurst(c, w * 0.5f, h * 0.5f, h * 0.24f, (p - effectStart) / 1.1f)
    if (!after) dgCompiling(c, w * 0.5f, h * 0.5f, h * 0.07f, t, Dg.window(p, SC_NEW, SC_NEW + 0.05f, SC_NEW + SC_HITCH - 0.05f, SC_NEW + SC_HITCH))
    FrameGraph.draw(c, w * 0.5f, h * 0.04f, w * 0.96f, h * 0.3f, t, u, if (after) hybridTimes else specializedTimes)
    Dg.rr(c, w * 0.04f, h * 0.04f, w * 0.46f, h * 0.17f, u * 2.5f, 0xCC0B121B.toInt())
    Dg.meter(c, w * 0.04f + u * 3f, h * 0.105f, w * 0.46f - u * 2f, u, "GPU", if (after) 0.74f else 0.48f, if (after) AMBER else TEAL)
}

/* ---------------------------------------------------------------- shader cache */

private const val LAUNCH = 2.4f
private val LAUNCH_SPIKES = floatArrayOf(0.35f, 0.95f, 1.7f)

/** One launch's frame times, drawn from its start up to [progress] seconds, with [spikes] or flat. */
private fun launchGraph(c: Canvas, l: Float, t: Float, r: Float, b: Float, u: Float, progress: Float, spikes: Boolean) {
    Dg.rr(c, l, t, r, b, u * 2f, 0xCC0B121B.toInt())
    val il = l + u * 2f
    val ir = r - u * 2f
    val base = b - u * 2.5f
    val top = t + u * 2f
    val x1 = il + (ir - il) * (progress / LAUNCH).coerceIn(0f, 1f)
    val yBase = base - (base - top) * 0.22f
    stroke.color = TEAL
    stroke.strokeWidth = u * 1f
    if (x1 > il) c.drawLine(il, yBase, x1, yBase, stroke)
    if (spikes) for (s in LAUNCH_SPIKES) {
        val x = il + (ir - il) * (s / LAUNCH)
        if (x <= x1) {
            stroke.color = CORAL
            stroke.strokeWidth = u * 1.6f
            c.drawLine(x, yBase, x, top + u * 0.5f, stroke)
            fill.color = CORAL
            c.drawCircle(x, top + u * 0.5f, u * 1.2f, fill)
        }
    }
    if (progress in 0f..LAUNCH) {
        fill.color = INK
        c.drawCircle(x1, yBase, u * 1.3f, fill)
    }
}

/**
 * Shader cache: three launches of the same game, one after another. Off compiles the same shaders every time
 * (the same hitches each launch); On saves them on the first launch and later launches run smoothly.
 */
internal val dgShaderCache = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = Dg.u(h)
    EmuKit.backdrop(c, w, h)
    val cycle = LAUNCH * 3f + 0.8f
    val p = Dg.frac(t / cycle) * cycle
    val rowH = h * 0.24f
    val gap = h * 0.07f
    val top0 = h * 0.08f
    for (i in 0 until 3) {
        val top = top0 + i * (rowH + gap)
        val progress = p - i * LAUNCH
        val cy = top + rowH / 2f
        // Launch tag: a play triangle with the launch number.
        val tx = w * 0.08f
        Dg.rr(c, tx - u * 7f, cy - u * 7f, tx + u * 7f, cy + u * 7f, u * 3f, if (progress >= 0f) 0xFF22334A.toInt() else 0x6622334A)
        EmuKit.label(c, EmuKit.num(i + 1), tx, cy, u * 9f, if (progress >= 0f) INK else MUTED)
        val spikes = !after || i == 0
        launchGraph(c, w * 0.17f, top, w * 0.82f, top + rowH, u, progress, spikes)
        // At the end of a launch: compiled again (gear) or loaded from the cache (check).
        val sx = w * 0.91f
        if (progress > 0f) {
            if (spikes) EmuKit.gear(c, sx, cy, u * 6f, if (progress < LAUNCH) AMBER else alpha(AMBER, 0.6f), t * 0.8f)
            else EmuKit.badge(c, sx, cy, u * 5.5f, true, u)
        }
    }
}

/* ---------------------------------------------------------------- loading then playing */

/**
 * A strip across the top: the loading part (a filling bar) and then play, where each hitch is a coral spike.
 * [p] is the time in the [cycle]; the white dot is now.
 */
private fun loadTimeline(c: Canvas, w: Float, h: Float, u: Float, p: Float, cycle: Float, loadEnd: Float, hitches: FloatArray, color: Int) {
    val l = w * 0.04f
    val r = w * 0.96f
    val top = h * 0.04f
    val b = h * 0.2f
    Dg.rr(c, l, top, r, b, u * 2.5f, 0xD90B121B.toInt())
    val il = l + u * 3f
    val ir = r - u * 3f
    fun x(s: Float) = il + (ir - il) * (s / cycle)
    val cy = (top + b) / 2f + u * 2f
    // Loading.
    Dg.rr(c, il, cy - u * 2f, x(loadEnd), cy + u * 2f, u * 2f, 0x26FFFFFF)
    Dg.rr(c, il, cy - u * 2f, x(min(p, loadEnd)), cy + u * 2f, u * 2f, color)
    // Play: a flat line with spikes.
    if (p > loadEnd) {
        stroke.color = TEAL
        stroke.strokeWidth = u * 0.9f
        c.drawLine(x(loadEnd) + u * 1.5f, cy, x(p), cy, stroke)
        for (s in hitches) if (s <= p) {
            stroke.color = CORAL
            stroke.strokeWidth = u * 1.5f
            c.drawLine(x(s), cy, x(s), top + u * 2.5f, stroke)
        }
    }
    fill.color = INK
    c.drawCircle(x(p), cy, u * 1.5f, fill)
}

/** The loading screen: dark, with a progress bar and, when compiling, a gear. */
private fun loadingScreen(c: Canvas, w: Float, h: Float, t: Float, u: Float, k: Float, compiling: Boolean, color: Int) {
    EmuKit.backdrop(c, w, h)
    val bl = w * 0.22f
    val br = w * 0.78f
    val y = h * 0.66f
    Dg.rr(c, bl, y - u * 2.2f, br, y + u * 2.2f, u * 2.2f, 0x26FFFFFF)
    Dg.rr(c, bl, y - u * 2.2f, bl + (br - bl) * k.coerceIn(0.03f, 1f), y + u * 2.2f, u * 2.2f, color)
    if (compiling) EmuKit.gear(c, w / 2f, h * 0.46f, u * 8f, AMBER, t * 0.7f)
    else GfxIcons.disc(c, w / 2f, h * 0.46f, u * 8f, TEAL)
}

private const val WS_CYCLE = 7.5f
private const val WS_LOAD_OFF = 1.2f
private const val WS_LOAD_ON = 3.0f
private const val WS_HITCH = 0.35f
private val WS_HITCHES = floatArrayOf(1.7f, 2.4f, 3.4f)
private val NO_HITCHES = floatArrayOf()

/**
 * Wait for shaders before starting: Off starts quickly and then hitches while shaders compile in play; On
 * compiles them on a longer loading screen (gear) and then plays smoothly.
 */
internal val dgWaitForShaders = PreviewDrawer { c, w, h, t, after, scene, _ ->
    val u = Dg.u(h)
    val p = Dg.frac(t / WS_CYCLE) * WS_CYCLE
    val load = if (after) WS_LOAD_ON else WS_LOAD_OFF
    val hitches = if (after) NO_HITCHES else WS_HITCHES
    if (p < load) {
        loadingScreen(c, w, h, t, u, p / load, after, if (after) AMBER else TEAL)
    } else {
        val sceneT = if (after) t else heldTime(t, WS_CYCLE, WS_HITCHES, WS_HITCH)
        scene.draw(c, w, h, sceneT, PLAIN)
        if (!after) {
            var k = 0f
            for (s in WS_HITCHES) k = maxOf(k, Dg.window(p, s, s + 0.04f, s + WS_HITCH - 0.04f, s + WS_HITCH))
            dgCompiling(c, w * 0.5f, h * 0.5f, h * 0.07f, t, k)
        }
    }
    loadTimeline(c, w, h, u, p, WS_CYCLE, load, hitches, if (after) AMBER else TEAL)
}

/* ---------------------------------------------------------------- cache hi-res textures */

private const val CT_CYCLE = 7.5f
private const val CT_LOAD_OFF = 1.0f
private const val CT_LOAD_ON = 2.6f
private const val CT_HITCH = 0.25f
/** Play time at which each new wall (1, 2, 3) finishes loading its texture when nothing is prefetched. */
private val CT_LOADED = floatArrayOf(0.8f, 3.0f, 5.2f)
/** The same moments on the cycle clock (after loading, plus the hitches before them). */
private val CT_HITCHES = FloatArray(3) { CT_LOAD_OFF + CT_LOADED[it] + it * CT_HITCH }

/**
 * Prefetch custom textures: walking past walls from a texture pack. Off loads each texture the first time it is
 * seen: a blurry placeholder, a hitch, then the detail; RAM use stays low. On loads the whole pack on a longer
 * loading screen into RAM, and every wall arrives sharp.
 */
internal val dgCacheHiresTextures = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = Dg.u(h)
    val p = Dg.frac(t / CT_CYCLE) * CT_CYCLE
    val load = if (after) CT_LOAD_ON else CT_LOAD_OFF
    val ram = if (after) 0.25f + 0.5f * Dg.smooth(0f, load, p) else 0.22f
    if (p < load) {
        loadingScreen(c, w, h, t, u, p / load, false, if (after) AMBER else TEAL)
    } else {
        c.drawColor(0xFF0B0F14.toInt())
        // Walls slide past; play time stops during each hitch.
        val playT = if (after) p - load else {
            var lost = 0f
            for (s in CT_HITCHES) if (p > s) lost += min(p - s, CT_HITCH)
            p - load - lost
        }
        // A new wall every 2.2 s of play; wall k (k ≥ 1) comes into view 0.6 s before its texture is loaded.
        val speed = w * 0.3f
        val pitch = speed * 2.2f
        val panelW = pitch - w * 0.04f
        val x0 = w - speed * 0.2f - pitch
        val scroll = playT * speed
        val first = floor((scroll - x0) / pitch).toInt() - 1
        val top = h * 0.25f
        val bt = h * 0.8f
        for (k in first..first + 3) {
            val x = x0 + k * pitch - scroll
            if (x > w || x + panelW < 0f) continue
            val sharp = after || k <= 0 || k > CT_LOADED.size || playT >= CT_LOADED[k - 1]
            val tex = if (sharp) DgTextures.hi else DgTextures.lo
            c.save()
            Dg.clipRound(c, x, top, x + panelW, bt, u * 2f)
            val off = GfxKit.hash(k + 3) * 0.4f
            GfxKit.src.set((tex.width * off).toInt(), 0, (tex.width * (off + 0.6f)).toInt(), tex.height)
            GfxKit.dst.set(x, top, x + panelW, bt)
            c.drawBitmap(tex, GfxKit.src, GfxKit.dst, GfxKit.smooth)
            c.restore()
        }
        if (!after) {
            var k = 0f
            for (s in CT_HITCHES) k = maxOf(k, Dg.window(p, s, s + 0.03f, s + CT_HITCH - 0.03f, s + CT_HITCH))
            if (k > 0.01f) {
                stroke.color = alpha(CORAL, k)
                stroke.strokeWidth = u * 1.2f
                Dg.rrs(c, u * 1f, u * 1f, w - u * 1f, h - u * 1f, u * 3f, alpha(CORAL, 0.7f * k), u * 1.2f)
            }
        }
    }
    loadTimeline(c, w, h, u, p, CT_CYCLE, load, if (after) NO_HITCHES else CT_HITCHES, if (after) AMBER else TEAL)
    Dg.rr(c, w * 0.04f, h * 0.84f, w * 0.96f, h * 0.97f, u * 2.5f, 0xD90B121B.toInt())
    Dg.meter(c, w * 0.04f + u * 3f, h * 0.905f, w * 0.96f - u * 3f, u, "RAM", ram, if (after) AMBER else TEAL)
}
