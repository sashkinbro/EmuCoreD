// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import com.sbro.emucored.ui.common.helppreview.EmuKit.AMBER
import com.sbro.emucored.ui.common.helppreview.EmuKit.BLUE
import com.sbro.emucored.ui.common.helppreview.EmuKit.CORAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.GOLD
import com.sbro.emucored.ui.common.helppreview.EmuKit.GREEN
import com.sbro.emucored.ui.common.helppreview.EmuKit.INK
import com.sbro.emucored.ui.common.helppreview.EmuKit.MUTED
import com.sbro.emucored.ui.common.helppreview.EmuKit.SURFACE_HI
import com.sbro.emucored.ui.common.helppreview.EmuKit.TEAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.alpha
import com.sbro.emucored.ui.common.helppreview.EmuKit.ease
import com.sbro.emucored.ui.common.helppreview.EmuKit.fill
import com.sbro.emucored.ui.common.helppreview.EmuKit.path
import com.sbro.emucored.ui.common.helppreview.EmuKit.rect
import com.sbro.emucored.ui.common.helppreview.EmuKit.stroke
import com.sbro.emucored.ui.common.helppreview.RetroKit.frac
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.min
import kotlin.math.sin

// SNES processors and cartridge chips: clock speeds, the multiply unit, coprocessor sync and emulation level,
// run-ahead and the power-on memory state.

/** The processor an overclock preview is about, with the scene that shows its slowdown. */
internal enum class RetroClock(val tag: String, val color: Int, val slowFps: Int, val fastFps: Int) {
    CPU("CPU", TEAL, 41, 60),
    SA1("SA-1", BLUE, 36, 60),
    SUPER_FX("GSU", GOLD, 12, 24)
}

/** A small card in the top-left: the chip and its clock as a percentage. */
private fun clockCard(c: Canvas, u: Float, tag: String, color: Int, pct: String, lit: Float) {
    val l = u * 4f
    val t = u * 4f
    EmuKit.card(c, l, t, l + u * 40f, t + u * 18f, u)
    EmuKit.chip(c, l + u * 10f, t + u * 9f, u * 10f, color, tag, u, lit)
    EmuKit.label(c, pct, l + u * 29f, t + u * 9f, u * 7.5f, color)
}

/** A flat-shaded polygon scene in SNES pixels: a rotating low-poly beacon over a scrolling grid. */
private fun superFxScene(f: PixelFrame, t: Float, b: Bitmap, bc: Canvas) {
    bc.drawColor(0xFF0B1630.toInt())
    val w = b.width.toFloat()
    val h = b.height.toFloat()
    val p = RetroKit.nearest
    p.style = Paint.Style.FILL
    // Grid floor lines.
    p.color = 0xFF27406E.toInt()
    val horizon = h * 0.45f
    bc.drawRect(0f, horizon, w, h, p)
    p.color = 0xFF3F9C7A.toInt()
    for (i in -6..6) bc.drawLine(w / 2f + i * w * 0.05f, horizon, w / 2f + i * w * 0.55f, h, p)
    val s = frac(t * 0.8f)
    for (k in 0 until 5) {
        val z = 1f + k - s
        val y = horizon + h * 0.55f * (0.9f / z)
        if (y < h && y > horizon + 3f) bc.drawLine(0f, y, w, y, p)
    }
    // A rotating faceted beacon: an eight-sided double pyramid, flat shaded.
    val cx = w * 0.5f
    val cy = h * 0.42f
    val r = h * 0.26f
    val n = 6
    for (k in 0 until n) {
        val a0 = t * 1.3f + k * (2f * Math.PI.toFloat() / n)
        val a1 = a0 + 2f * Math.PI.toFloat() / n
        val z0 = sin(a0)
        val z1 = sin(a1)
        if (z0 + z1 < 0f) continue
        val x0 = cx + cos(a0) * r * 0.7f
        val x1 = cx + cos(a1) * r * 0.7f
        val lit = ((cos((a0 + a1) / 2f + 0.8f) + 1f) / 2f)
        for (half in 0..1) {
            path.reset()
            path.moveTo(x0, cy)
            path.lineTo(x1, cy)
            path.lineTo(cx, if (half == 0) cy - r else cy + r * 0.8f)
            path.close()
            p.color = MiniScene.mix(0xFF6B3A1E.toInt(), if (half == 0) 0xFFFFD24A.toInt() else 0xFFD88A3C.toInt(), lit)
            bc.drawPath(path, p)
        }
    }
    b.getPixels(f.px, 0, f.w, 0, 0, f.w, f.h)
}

private var fxBitmap: Bitmap? = null
private var fxCanvas: Canvas? = null

/**
 * Overclocking one SNES processor. Less (100%): busy scenes slow down, shown by the frame rate and, for the
 * Super FX, a choppy polygon animation. More (200%): the scene keeps full speed.
 */
internal fun retroOverclock(clock: RetroClock) = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    val fps = if (after) clock.fastFps else clock.slowFps
    val shown = floor(t * fps) / fps
    when (clock) {
        RetroClock.SUPER_FX -> {
            val f = RetroKit.frame("sfx", 128, 72)
            val b = fxBitmap?.takeIf { it.width == 128 } ?: Bitmap.createBitmap(128, 72, Bitmap.Config.ARGB_8888).also {
                fxBitmap = it
                fxCanvas = Canvas(it)
            }
            superFxScene(f, shown, b, fxCanvas!!)
            RetroKit.fill(c, f, w, h)
        }
        else -> {
            // Game time itself slows when the processor can't keep up.
            val gt = if (after) shown else shown * (clock.slowFps / 60f)
            val f = RetroKit.frame(if (clock == RetroClock.CPU) "ocC" else "ocS", 128, 72)
            val look = RetroLooks.SNES
            RetroKit.platformer(f, gt, look, cam = gt * 18f, heroX = 22)
            val pal = RetroKit.heroPal(look)
            // A swarm of shots (SA-1 games) or slimes (CPU) loads the frame.
            val count = 12
            for (i in 0 until count) {
                val a = gt * 1.6f + i * (2f * Math.PI.toFloat() / count)
                val rr = 18f + 6f * sin(gt * 2f + i)
                val x = (86f + cos(a) * rr * 1.3f).toInt()
                val y = (30f + sin(a) * rr * 0.8f).toInt()
                if (clock == RetroClock.SA1) f.sprite(Sprites.ORB, x - 4, y - 4, pal)
                else f.sprite(if (i % 2 == 0) Sprites.SLIME_A else Sprites.SLIME_B, x - 6, y - 4, pal)
            }
            RetroKit.fill(c, f, w, h)
        }
    }
    clockCard(c, u, clock.tag, clock.color, if (after) "200%" else "100%", if (after) 1f else 0.6f + 0.4f * frac(t * 2f))
    EmuKit.readout(c, w - u * 18f, h - u * 10f, EmuKit.num(fps), "fps", if (after) GREEN else AMBER, u, 8f)
}

// ---------------------------------------------------------------------------------------------------
// CPU fast math: the multiply unit's result with or without its delay.
// ---------------------------------------------------------------------------------------------------

/**
 * The CPU hands 12 × 7 to the multiply unit; a row of eight cycle ticks fills. A ROM hack reads the result
 * after two ticks. Off, the result is not ready (it shows ?? and the read fails), arriving only at tick 8;
 * on, 84 is there at once and the early read gets it.
 */
internal val retroFastMath = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val period = 3.6f
    val p = frac(t / period)
    val tick = (p * 11f).toInt().coerceAtMost(10)
    val ready = after || tick >= 8
    val readAt = 2
    val cy = h * 0.36f
    // CPU, multiply unit, result register.
    val x0 = w * 0.16f
    val x1 = w * 0.5f
    val x2 = w * 0.84f
    EmuKit.chip(c, x0, cy, u * 18f, TEAL, "CPU", u)
    GfxIcons.arrow(c, x0 + u * 13f, cy, x1 - u * 17f, cy, u * 1.1f, alpha(TEAL, 0.8f))
    EmuKit.card(c, x1 - u * 15f, cy - u * 10f, x1 + u * 15f, cy + u * 10f, u, alpha(TEAL, 0.5f))
    EmuKit.label(c, "12×7", x1, cy, u * 8f, INK)
    GfxIcons.arrow(c, x1 + u * 16f, cy, x2 - u * 13f, cy, u * 1.1f, alpha(if (ready) GREEN else MUTED, 0.8f))
    val resultColor = if (ready) GREEN else AMBER
    EmuKit.card(c, x2 - u * 12f, cy - u * 10f, x2 + u * 12f, cy + u * 10f, u, alpha(resultColor, 0.6f))
    EmuKit.label(c, if (ready) "84" else "??", x2, cy, u * 9f, resultColor)
    // Cycle ticks.
    val tl = w * 0.2f
    val tr = w * 0.8f
    val ty = h * 0.72f
    val cell = (tr - tl) / 8f
    for (i in 0 until 8) {
        val lit = if (after) true else i < tick
        rect.set(tl + i * cell + u * 0.6f, ty - u * 4f, tl + (i + 1) * cell - u * 0.6f, ty + u * 4f)
        fill.style = Paint.Style.FILL
        fill.color = if (lit) alpha(if (after) GREEN else TEAL, if (after) 0.35f else 0.85f) else SURFACE_HI
        c.drawRoundRect(rect, u, u, fill)
    }
    // The early read, between tick 2 and 3.
    val rx = tl + readAt * cell
    stroke.color = INK
    stroke.strokeWidth = u * 0.7f
    c.drawLine(rx, ty - u * 7f, rx, ty + u * 7f, stroke)
    if (tick >= readAt) {
        val ok = after
        EmuKit.badge(c, rx, ty + u * 13f, u * 4f, ok, u)
    }
}

// ---------------------------------------------------------------------------------------------------
// Coprocessor sync and emulation level.
// ---------------------------------------------------------------------------------------------------

/** A small cartridge outline with a chip on it, for "the coprocessor in the cartridge". */
private fun cartridge(c: Canvas, cx: Float, cy: Float, s: Float, color: Int, u: Float) {
    fill.style = Paint.Style.FILL
    fill.color = 0xFF3A3F4A.toInt()
    path.reset()
    path.moveTo(cx - s * 0.5f, cy - s * 0.42f)
    path.lineTo(cx + s * 0.5f, cy - s * 0.42f)
    path.lineTo(cx + s * 0.5f, cy + s * 0.3f)
    path.lineTo(cx + s * 0.38f, cy + s * 0.42f)
    path.lineTo(cx - s * 0.38f, cy + s * 0.42f)
    path.lineTo(cx - s * 0.5f, cy + s * 0.3f)
    path.close()
    c.drawPath(path, fill)
    rect.set(cx - s * 0.36f, cy - s * 0.32f, cx + s * 0.36f, cy + s * 0.02f)
    fill.color = 0xFF5A6172.toInt()
    c.drawRoundRect(rect, u, u, fill)
    // Gold contacts.
    fill.color = alpha(GOLD, 0.8f)
    for (i in 0 until 7) {
        val x = cx - s * 0.33f + i * s * 0.11f
        c.drawRect(x, cy + s * 0.3f, x + s * 0.06f, cy + s * 0.42f, fill)
    }
    rect.set(cx - s * 0.14f, cy + s * 0.06f, cx + s * 0.14f, cy + s * 0.22f)
    fill.color = SURFACE_HI
    c.drawRoundRect(rect, u * 0.5f, u * 0.5f, fill)
    stroke.color = color
    stroke.strokeWidth = u * 0.5f
    c.drawRoundRect(rect, u * 0.5f, u * 0.5f, stroke)
}

/**
 * Two timelines scroll left: the console CPU and the cartridge coprocessor. Off, they stop to sync after
 * every short step (many links, more work); on, each runs ahead and they sync only when needed.
 */
internal val retroDelayedSync = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val l = w * 0.2f
    val r = w * 0.94f
    val yA = h * 0.3f
    val yB = h * 0.58f
    EmuKit.chip(c, w * 0.09f, yA, u * 13f, TEAL, "CPU", u)
    cartridge(c, w * 0.09f, yB, u * 17f, AMBER, u)
    val span = r - l
    val step = if (after) span / 2.2f else span / 9f
    val off = frac(t * 0.35f * span / step) * step
    c.save()
    c.clipRect(l, 0f, r, h)
    var x = l - step + (step - off)
    while (x < r + step) {
        val gap = u * 1.4f
        EmuKit.block(c, x + gap, yA - u * 5f, x + step - gap, yA + u * 5f, alpha(TEAL, 0.8f), u)
        EmuKit.block(c, x + gap, yB - u * 5f, x + step - gap, yB + u * 5f, alpha(AMBER, 0.8f), u)
        // The sync link at the end of each step.
        val sx = x + step
        stroke.color = alpha(INK, 0.75f)
        stroke.strokeWidth = u * 0.6f
        c.drawLine(sx, yA + u * 5f, sx, yB - u * 5f, stroke)
        fill.style = Paint.Style.FILL
        fill.color = INK
        c.drawCircle(sx, (yA + yB) / 2f, u * 1.2f, fill)
        x += step
    }
    c.restore()
    val load = (if (after) 0.42f else 0.74f) + 0.03f * sin(t * 4f)
    val gx = w * 0.5f
    val gy = h * 0.9f
    RetroKit.load(c, gx, gy, u, load, after)
}

/**
 * Coprocessor emulation level. Off (low-level): the chip's firmware file feeds the chip, which runs every
 * instruction (a stream of small bars, a higher load). On (HLE): one built-in routine stands in for it.
 */
internal val retroPreferHle = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val cy = h * 0.42f
    cartridge(c, w * 0.16f, cy, u * 26f, if (after) TEAL else AMBER, u)
    val l = w * 0.32f
    val r = w * 0.9f
    EmuKit.card(c, l, cy - u * 16f, r, cy + u * 16f, u)
    if (!after) {
        // Firmware file in, many small instructions out.
        val fx = l + u * 9f
        rect.set(fx - u * 5f, cy - u * 7f, fx + u * 5f, cy + u * 7f)
        fill.style = Paint.Style.FILL
        fill.color = SURFACE_HI
        c.drawRoundRect(rect, u, u, fill)
        stroke.color = AMBER
        stroke.strokeWidth = u * 0.5f
        c.drawRoundRect(rect, u, u, stroke)
        EmuKit.label(c, ".rom", fx, cy, u * 3.6f, AMBER)
        val ll = fx + u * 8f
        c.save()
        c.clipRect(ll, cy - u * 14f, r - u * 2f, cy + u * 14f)
        val step = u * 4f
        val off = frac(t * 2.4f) * step
        var x = ll - step + off
        var i = 0
        while (x < r) {
            val bh = u * (3f + 8f * RetroKit.hash2(i - floor(t * 2.4f).toInt(), 3))
            rect.set(x, cy - bh, x + step * 0.6f, cy + bh)
            fill.color = alpha(AMBER, 0.85f)
            c.drawRoundRect(rect, u * 0.5f, u * 0.5f, fill)
            x += step
            i--
        }
        c.restore()
    } else {
        EmuKit.block(c, l + u * 6f, cy - u * 9f, r - u * 6f, cy + u * 9f, alpha(TEAL, 0.85f), u)
        EmuKit.label(c, "HLE", (l + r) / 2f, cy, u * 8f, 0xFF0B121B.toInt())
    }
    if (!after) EmuKit.label(c, "LLE", (l + r) / 2f, cy + u * 23f, u * 7.5f, AMBER)
    val load = (if (after) 0.32f else 0.71f) + 0.03f * sin(t * 4f)
    val gy = h * 0.9f
    RetroKit.load(c, w * 0.5f, gy, u, load, after)
}

// ---------------------------------------------------------------------------------------------------
// Run-ahead: how many frames pass between a press and the reaction on screen.
// ---------------------------------------------------------------------------------------------------

/** One small film frame: ground and the hero, standing or in the air. */
private fun filmFrame(f: PixelFrame, jumping: Boolean) {
    val look = RetroLooks.SNES
    f.clear(look[Role.SKY_LOW])
    f.rect(0, 0, f.w, 8, RetroKit.mix(look[Role.SKY_TOP], look[Role.SKY_LOW], 0.4f))
    f.rect(0, f.h - 5, f.w, 5, look[Role.DIRT])
    f.rect(0, f.h - 5, f.w, 1, look[Role.GRASS])
    val pal = RetroKit.heroPal(look)
    f.sprite(Sprites.HERO_A, (f.w - 12) / 2, f.h - 5 - 14 - (if (jumping) 6 else 0), pal)
}

private val filmFrames = arrayOfNulls<PixelFrame>(6)

/**
 * A film strip of six frames. The button goes down at frame 1. Off, the hero leaves the ground two frames
 * later; with one frame of run-ahead, one frame later, while a hidden extra frame is simulated behind each
 * one (the extra work). A pill gives the delay.
 */
internal val retroRunAhead = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val n = 6
    val l = w * 0.05f
    val r = w * 0.95f
    val gap = u * 2.5f
    val cw = (r - l - gap * (n - 1)) / n
    val ch = cw * 0.9f
    val top = h * 0.36f - ch / 2f
    val lag = if (after) 1 else 2
    val press = 1
    val period = 3.6f
    val play = (frac(t / period) * (n + 1.5f)).toInt()
    for (i in 0 until n) {
        val x = l + i * (cw + gap)
        if (after) {
            // The hidden frame the core runs ahead.
            rect.set(x + u * 1.6f, top - u * 1.6f, x + cw + u * 1.6f, top + ch - u * 1.6f)
            fill.style = Paint.Style.FILL
            fill.color = alpha(BLUE, 0.22f)
            c.drawRoundRect(rect, u, u, fill)
            stroke.color = alpha(BLUE, 0.6f)
            stroke.strokeWidth = u * 0.4f
            c.drawRoundRect(rect, u, u, stroke)
        }
        val f = filmFrames[i] ?: PixelFrame(28, 24).also { filmFrames[i] = it }
        val reached = i <= play
        filmFrame(f, jumping = i >= press + lag)
        RetroKit.dst.set(x, top, x + cw, top + ch)
        c.saveLayerAlpha(x, top, x + cw, top + ch, if (reached) 255 else 70)
        f.drawTo(c, RetroKit.dst)
        c.restore()
        val hl = i == press + lag && reached
        stroke.color = if (hl) (if (after) GREEN else AMBER) else 0x40FFFFFF
        stroke.strokeWidth = u * (if (hl) 0.9f else 0.4f)
        rect.set(x, top, x + cw, top + ch)
        c.drawRoundRect(rect, u * 0.6f, u * 0.6f, stroke)
        EmuKit.label(c, EmuKit.num(i), x + cw / 2f, top + ch + u * 5.5f, u * 6f, MUTED)
    }
    // The press marker under frame 1 and the delay span.
    val px = l + press * (cw + gap) + cw / 2f
    val ex = l + (press + lag) * (cw + gap) + cw / 2f
    val by = top + ch + u * 15f
    val pressed = play >= press
    fill.color = if (pressed) CORAL else alpha(CORAL, 0.35f)
    c.drawCircle(px, by, u * 3.2f, fill)
    stroke.color = alpha(INK, 0.6f)
    stroke.strokeWidth = u * 0.6f
    c.drawLine(px + u * 4f, by, ex, by, stroke)
    c.drawLine(ex, by - u * 2.5f, ex, by + u * 2.5f, stroke)
    EmuKit.readout(c, w / 2f, h - u * 9f, if (after) "17" else "33", "ms", if (after) GREEN else AMBER, u, 7.5f)
    if (pressed && play < press + lag) {
        // Waiting for the reaction: a pulse on the delay line.
        val k = frac(t * 3f)
        EmuKit.glow(c, px + (ex - px) * k, by, u * 1.2f, alpha(INK, 0.8f))
    }
}

// ---------------------------------------------------------------------------------------------------
// Entropy: what memory holds when the console powers on.
// ---------------------------------------------------------------------------------------------------

/**
 * A grid of work RAM bytes, refilled at every power-on (the power glyph lights). Low: a regular pattern with
 * only a few random bytes; High: every byte random, different each time.
 */
internal val retroEntropy = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val period = 2.6f
    val boot = floor(t / period).toInt()
    val since = t - boot * period
    val cols = 16
    val rows = 8
    val gl = w * 0.17f
    val gr = w * 0.94f
    val cell = min((gr - gl) / cols, h * 0.78f / rows)
    val gt = (h - cell * rows) / 2f
    val reveal = ease(since / 0.8f)
    for (y in 0 until rows) for (x in 0 until cols) {
        val i = y * cols + x
        val shown = (i.toFloat() / (rows * cols)) < reveal
        val v = when {
            after -> RetroKit.hash2(i, boot * 31 + 7)
            RetroKit.hash2(i, boot * 17 + 3) < 0.07f -> RetroKit.hash2(i + 500, boot)
            else -> if (((x + y) and 1) == 0) 0f else 1f
        }
        rect.set(gl + x * cell + u * 0.35f, gt + y * cell + u * 0.35f, gl + (x + 1) * cell - u * 0.35f, gt + (y + 1) * cell - u * 0.35f)
        fill.style = Paint.Style.FILL
        fill.color = if (!shown) SURFACE_HI else MiniScene.mix(0xFF16324A.toInt(), if (after) AMBER else TEAL, 0.15f + 0.85f * v)
        c.drawRoundRect(rect, u * 0.5f, u * 0.5f, fill)
    }
    // Power glyph that lights at each boot.
    val px = w * 0.085f
    val py = h * 0.5f
    val on = 1f - ease((since - 0.2f) / 1f)
    EmuKit.glow(c, px, py, u * 6f, alpha(if (after) AMBER else TEAL, 0.25f * on))
    val r = u * 5.5f
    rect.set(px - r, py - r, px + r, py + r)
    stroke.color = MiniScene.mix(MUTED, if (after) AMBER else TEAL, on)
    stroke.strokeWidth = u * 1.1f
    c.drawArc(rect, -60f, 300f, false, stroke)
    c.drawLine(px, py - r * 1.25f, px, py - r * 0.1f, stroke)
    EmuKit.label(c, "RAM", px, py + u * 13f, u * 5.5f, MUTED)
}
