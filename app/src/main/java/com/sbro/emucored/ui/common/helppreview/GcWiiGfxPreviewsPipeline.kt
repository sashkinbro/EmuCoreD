// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import com.sbro.emucored.ui.common.helppreview.EmuKit.AMBER
import com.sbro.emucored.ui.common.helppreview.EmuKit.BLUE
import com.sbro.emucored.ui.common.helppreview.EmuKit.CORAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.GREEN
import com.sbro.emucored.ui.common.helppreview.EmuKit.INK
import com.sbro.emucored.ui.common.helppreview.EmuKit.MUTED
import com.sbro.emucored.ui.common.helppreview.EmuKit.TEAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.alpha
import com.sbro.emucored.ui.common.helppreview.EmuKit.fill
import com.sbro.emucored.ui.common.helppreview.EmuKit.stroke
import kotlin.math.floor
import kotlin.math.min
import kotlin.math.sin

// How the GameCube's frame buffers move: the EFB (the GPU's on-chip picture), copies to textures or RAM, the
// XFB that goes to the TV, and the CPU and GPU work around them. Mostly diagrams with the live GameCube-style
// world inside the nodes.

private val thumb = GcWorld.Shot(1f)

/** The live world picture sized for a node's inside, cached for the frame. */
private fun worldThumb(w: Float, h: Float, t: Float): Bitmap = thumb.get(w, h, t)

/** Draws [b] into a rounded rectangle. */
private fun picture(c: Canvas, b: Bitmap, l: Float, t: Float, r: Float, bt: Float, rad: Float, paint: Paint = GfxKit.smooth) {
    c.save()
    Dg.clipRound(c, l, t, r, bt, rad)
    Dg.bitmap(c, b, l, t, r, bt, paint)
    c.restore()
}

private fun fps(c: Canvas, cx: Float, cy: Float, u: Float, value: String, good: Boolean) =
    EmuKit.readout(c, cx, cy, value, "fps", if (good) GREEN else AMBER, u, 9f)

/**
 * EFB copies to texture only: the rendered picture in the EFB is copied to a GPU texture (TEX). Off also writes
 * every copy back to the console's RAM, slowly and with the CPU waiting; On skips the RAM copy and runs faster.
 */
internal val dgEfbTextureOnly = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = Dg.u(h)
    EmuKit.backdrop(c, w, h)
    val hdr = Dg.nodeHeader(u)
    // EFB with the live picture.
    val el = w * 0.04f
    val er = w * 0.44f
    val et = h * 0.07f
    val eb = h * 0.72f
    Dg.node(c, el, et, er, eb, "EFB", TEAL, u)
    val pw = er - el - u * 5f
    val ph = eb - et - hdr - u * 2.5f
    val b = worldThumb(pw, ph, t)
    picture(c, b, el + u * 2.5f, et + hdr, er - u * 2.5f, eb - u * 2.5f, u * 2f)
    // Texture copy on the GPU.
    val rl = w * 0.6f
    val rr = w * 0.96f
    Dg.node(c, rl, h * 0.07f, rr, h * 0.44f, "TEX", TEAL, u)
    picture(c, b, rl + u * 2.5f, h * 0.07f + hdr, rr - u * 2.5f, h * 0.44f - u * 2.5f, u * 2f)
    Dg.link(c, er + u * 1.5f, h * 0.26f, rl - u * 1.5f, h * 0.26f, t, TEAL, u, 1.1f)
    // RAM copy.
    val mt = h * 0.53f
    val mb = h * 0.93f
    Dg.node(c, rl, mt, rr, mb, "RAM", AMBER, u, if (after) 0.25f else 1f)
    val inL = rl + u * 2.5f
    val inR = rr - u * 2.5f
    val inT = mt + hdr
    val inB = mb - u * 2.5f
    if (after) {
        Dg.ram(c, (rl + rr) / 2f, (inT + inB) / 2f, (inR - inL) * 0.62f, 0.25f)
        Dg.link(c, er + u * 1.5f, h * 0.6f, rl - u * 1.5f, h * 0.7f, t, AMBER, u, 0.4f, active = 0f)
        fps(c, (el + er) / 2f, h * 0.86f, u, "60", true)
    } else {
        // The copy arrives in RAM line by line while the CPU waits.
        val k = Dg.frac(t * 0.45f)
        c.save()
        c.clipRect(inL, inT, inR, inT + (inB - inT) * k)
        picture(c, b, inL, inT, inR, inB, u * 2f)
        c.restore()
        Dg.ram(c, (rl + rr) / 2f, (inT + inB) / 2f, (inR - inL) * 0.62f, 1f - 0.75f * k)
        Dg.link(c, er + u * 1.5f, h * 0.6f, rl - u * 1.5f, h * 0.7f, t, AMBER, u, 0.45f, packets = 2)
        fps(c, (el + er) / 2f - u * 7f, h * 0.86f, u, "51", false)
        Dg.hourglass(c, er - u * 2f, h * 0.86f, u * 9f, CORAL, Dg.smooth(0.85f, 1f, Dg.frac(t * 0.6f)))
    }
}

/**
 * XFB copies to texture only: the finished frame (XFB) goes to the TV. Off routes it through the console's RAM
 * first; On sends it straight from the GPU, with less work.
 */
internal val dgXfbTextureOnly = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = Dg.u(h)
    EmuKit.backdrop(c, w, h)
    val hdr = Dg.nodeHeader(u)
    val xl = w * 0.04f
    val xr = w * 0.38f
    val xt = h * 0.07f
    val xb = h * 0.6f
    Dg.node(c, xl, xt, xr, xb, "XFB", TEAL, u)
    val b = worldThumb(xr - xl - u * 5f, xb - xt - hdr - u * 2.5f, t)
    picture(c, b, xl + u * 2.5f, xt + hdr, xr - u * 2.5f, xb - u * 2.5f, u * 2f)
    val tl = w * 0.6f
    val tr = w * 0.96f
    val tt = h * 0.1f
    val tb = h * 0.56f
    Dg.tv(c, tl, tt, tr, tb, u) { cc, l, top, r, bt -> Dg.bitmap(cc, b, l, top, r, bt, GfxKit.smooth) }
    val ml = w * 0.37f
    val mr = w * 0.63f
    val mt = h * 0.68f
    val mb = h * 0.95f
    Dg.node(c, ml, mt, mr, mb, "RAM", AMBER, u, if (after) 0.25f else 1f)
    Dg.ram(c, (ml + mr) / 2f, (mt + hdr + mb - u * 2.5f) / 2f, (mr - ml) * 0.5f, if (after) 0.25f else 1f)
    if (after) {
        Dg.link(c, xr + u * 1.5f, h * 0.33f, tl - u * 1.5f, h * 0.33f, t, TEAL, u, 1.1f)
        Dg.link(c, (xl + xr) / 2f, xb + u * 1.5f, ml - u * 1.5f, (mt + mb) / 2f, t, AMBER, u, 0.4f, active = 0f)
        fps(c, w * 0.17f, h * 0.82f, u, "60", true)
    } else {
        Dg.link(c, xr + u * 1.5f, h * 0.33f, tl - u * 1.5f, h * 0.33f, t, TEAL, u, 1f, active = 0f)
        Dg.link(c, (xl + xr) / 2f, xb + u * 1.5f, ml - u * 1.5f, (mt + mb) / 2f, t, AMBER, u, 0.5f, packets = 2)
        Dg.link(c, mr + u * 1.5f, (mt + mb) / 2f, (tl + tr) / 2f, tb + u * 3f, t + 0.3f, AMBER, u, 0.5f, packets = 2)
        fps(c, w * 0.17f, h * 0.82f, u, "52", false)
    }
}

// Lane patterns: (lane, from, to, kind) in refreshes from the frame start.
private val deferOff = floatArrayOf(
    0f, 0f, 0.22f, Lanes.WORK.toFloat(), 0f, 0.22f, 0.38f, Lanes.WAIT.toFloat(),
    0f, 0.38f, 0.6f, Lanes.WORK.toFloat(), 0f, 0.6f, 0.76f, Lanes.WAIT.toFloat(),
    0f, 0.76f, 1.0f, Lanes.WORK.toFloat(), 0f, 1.0f, 1.14f, Lanes.WAIT.toFloat(),
    1f, 0.04f, 0.22f, Lanes.WORK.toFloat(), 1f, 0.22f, 0.36f, Lanes.COPY.toFloat(),
    1f, 0.42f, 0.6f, Lanes.WORK.toFloat(), 1f, 0.6f, 0.74f, Lanes.COPY.toFloat(),
    1f, 0.8f, 1.0f, Lanes.WORK.toFloat(), 1f, 1.0f, 1.14f, Lanes.COPY.toFloat()
)
private val deferOn = floatArrayOf(
    0f, 0f, 0.7f, Lanes.WORK.toFloat(),
    1f, 0.04f, 0.6f, Lanes.WORK.toFloat(), 1f, 0.6f, 0.78f, Lanes.COPY.toFloat()
)
private val CPU_GPU = arrayOf("CPU", "GPU")
private val CPU_GPU_COLORS = intArrayOf(BLUE, TEAL)

/** The amber EFB-copy key under lane diagrams. */
private fun copyKey(c: Canvas, w: Float, h: Float, u: Float) {
    val x = Lanes.l
    val y = h * 0.9f
    EmuKit.block(c, x, y - u * 3f, x + u * 8f, y + u * 3f, AMBER, u)
    EmuKit.label(c, "EFB → RAM", x + u * 11f, y, u * 7f, alpha(INK, 0.8f), Paint.Align.LEFT)
}

/**
 * Defer EFB copies to RAM: Off writes each EFB copy to RAM at once, so the CPU stops and waits (hatched)
 * several times a frame and misses the refresh; On queues the copies and does them together later, and the
 * CPU never waits.
 */
internal val dgDeferEfbCopies = PreviewDrawer { c, w, h, t, after, _, _ ->
    Lanes.setup(w, h, 2)
    Lanes.draw(c, w, h, t, CPU_GPU, CPU_GPU_COLORS, if (after) deferOn else deferOff, if (after) 1f else 1.25f)
    val u = Lanes.u
    fps(c, w * 0.5f, h * 0.15f, u, if (after) "60" else "48", after)
    copyKey(c, w, h, u)
}

private val mtOff = floatArrayOf(
    0f, 0f, 0.58f, Lanes.WORK.toFloat(), 0f, 0.58f, 1.2f, Lanes.ALT.toFloat()
)
private val mtOn = floatArrayOf(
    0f, 0f, 0.58f, Lanes.WORK.toFloat(), 1f, 0.12f, 0.74f, Lanes.ALT.toFloat()
)
private val THREADS = arrayOf("1", "2")
private val THREAD_COLORS = intArrayOf(BLUE, AMBER)

/**
 * Backend multithreading: Off, one thread both emulates (blue) and feeds the graphics driver (amber) and the
 * frame runs past the refresh; On hands the driver work to a second thread, in parallel.
 */
internal val dgBackendMultithreading = PreviewDrawer { c, w, h, t, after, _, _ ->
    Lanes.setup(w, h, 2)
    Lanes.altTag = "Vulkan"
    Lanes.draw(c, w, h, t, THREADS, THREAD_COLORS, if (after) mtOn else mtOff, if (after) 1f else 1.25f)
    Lanes.altTag = null
    fps(c, w * 0.5f, h * 0.15f, Lanes.u, if (after) "60" else "48", after)
}

/**
 * Immediate XFB: a button press and when the explorer's jump reaches the TV. Off waits for the console's next
 * scan-out (longer bar); On shows each XFB copy at once (shorter), but now and then a half-finished picture
 * flashes on screen.
 */
internal val dgImmediateXfb = PreviewDrawer { c, w, h, t, after, _, d ->
    val u = Dg.u(h)
    EmuKit.backdrop(c, w, h)
    val cycle = 2.6f
    val p = Dg.frac(t / cycle) * cycle
    val press = 0.35f
    val delay = if (after) 0.42f else 0.72f
    val jumpT = p - press - delay
    val jump = if (jumpT in 0f..0.7f) sin(jumpT / 0.7f * Math.PI.toFloat()) else 0f
    val tl = w * 0.04f
    val tr = w * 0.64f
    val tt = h * 0.05f
    val tb = h * 0.68f
    val glitch = after && Dg.frac(t / cycle) * cycle in 1.75f..1.86f
    Dg.tv(c, tl, tt, tr, tb, u) { cc, l, top, r, bt ->
        GcWorld.draw(cc, l, top, r, bt, t, jump = jump, hud = false)
        if (glitch) {
            // An intermediate picture: the bottom of the frame isn't drawn yet.
            val cut = top + (bt - top) * 0.52f
            fill.color = 0xFF0A111C.toInt()
            cc.drawRect(l, cut, r, bt, fill)
            fill.color = 0x66FFFFFF
            cc.drawRect(l, cut - u * 0.6f, r, cut, fill)
        }
    }
    // The button.
    val bx = w * 0.82f
    val by = h * 0.3f
    val br = h * 0.11f
    val pressK = Dg.window(p, press - 0.04f, press, press + 0.12f, press + 0.25f)
    EmuKit.glow(c, bx, by, br * 0.9f, alpha(TEAL, 0.5f * pressK), pressK)
    fill.color = 0xFF1A2230.toInt()
    c.drawCircle(bx, by + br * 0.12f, br * 1.08f, fill)
    fill.color = EmuKit.mix(0xFF3FB5A8.toInt(), 0xFF2A7F76.toInt(), pressK)
    c.drawCircle(bx, by + br * 0.1f * pressK, br * (1f - 0.08f * pressK), fill)
    fill.color = 0x44FFFFFF
    c.drawCircle(bx - br * 0.3f, by - br * 0.3f + br * 0.1f * pressK, br * 0.28f, fill)
    AudioAppKit.dp = d
    val touch = Dg.window(p, press - 0.25f, press - 0.05f, press + 0.3f, press + 0.5f)
    if (touch > 0.01f) {
        c.saveLayerAlpha(bx - br * 3f, by - br * 3f, bx + br * 3f, by + br * 3f, (255 * touch).toInt())
        AudioAppKit.finger(c, bx, by + br * 0.1f, br * 0.5f, pressK)
        c.restore()
    }
    // The response reaches the screen: a flash around the TV.
    val shown = Dg.window(p, press + delay, press + delay + 0.04f, press + delay + 0.25f, press + delay + 0.45f)
    if (shown > 0.01f) Dg.rrs(c, tl - u * 1.2f, tt - u * 1.2f, tr + u * 1.2f, tb + u * 1.2f, u * 4f, alpha(color(after), shown), u * 1.4f)
    // Latency bar from the press to the picture.
    val l = w * 0.06f
    val r = w * 0.94f
    val y = h * 0.84f
    val full = (r - l) * (delay / 0.9f)
    val grow = ((p - press) / delay).coerceIn(0f, 1f)
    val color = color(after)
    Dg.rr(c, l, y - u * 3.5f, r, y + u * 3.5f, u * 3.5f, 0x1FFFFFFF)
    if (p >= press) Dg.rr(c, l, y - u * 3.5f, l + full * grow, y + u * 3.5f, u * 3.5f, color)
    fill.color = INK
    c.drawCircle(l + u * 3.5f, y, u * 1.6f, fill)
    stroke.color = alpha(INK, 0.5f)
    stroke.strokeWidth = u * 0.6f
    c.drawLine(l + full, y - u * 6f, l + full, y + u * 6f, stroke)
    EmuKit.label(c, if (after) "33 ms" else "50 ms", min(r - u * 2f, l + full + u * 3f), y - u * 9f, u * 7.5f, color,
        if (l + full + u * 24f > r) Paint.Align.RIGHT else Paint.Align.LEFT)
}

private fun color(after: Boolean) = if (after) TEAL else AMBER

/** A refresh slot's tiny picture: a horizon and a ball that moves on with each new game frame. */
private fun slotPicture(c: Canvas, l: Float, t: Float, r: Float, b: Float, frame: Int, dim: Float) {
    c.save()
    Dg.clipRound(c, l, t, r, b, (b - t) * 0.12f)
    fill.color = EmuKit.mix(0xFF2F6CA8.toInt(), 0xFF101820.toInt(), dim)
    c.drawRect(l, t, r, b, fill)
    fill.color = EmuKit.mix(0xFF5DA444.toInt(), 0xFF101820.toInt(), dim)
    c.drawRect(l, t + (b - t) * 0.62f, r, b, fill)
    val k = Dg.frac(frame * 0.17f)
    fill.color = EmuKit.mix(0xFFFFD36B.toInt(), 0xFF101820.toInt(), dim)
    c.drawCircle(l + (r - l) * (0.15f + 0.7f * k), t + (b - t) * (0.62f - 0.3f * sin(k * Math.PI.toFloat())), (b - t) * 0.12f, fill)
    c.restore()
}

/**
 * Skip presenting duplicate frames: a 30 fps game on a 60 Hz display makes each picture twice. Off presents
 * the copy again on every refresh (a GPU tick each time); On skips the repeats and the GPU does less.
 */
internal val dgSkipDuplicateXfbs = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = Dg.u(h)
    EmuKit.backdrop(c, w, h)
    EmuKit.label(c, "30 fps", w * 0.05f, h * 0.12f, u * 8f, alpha(INK, 0.85f), Paint.Align.LEFT)
    EmuKit.label(c, "60 Hz", w * 0.95f, h * 0.12f, u * 8f, alpha(INK, 0.85f), Paint.Align.RIGHT)
    val sw = w * 0.16f
    val gap = w * 0.025f
    val top = h * 0.25f
    val bot = h * 0.58f
    val rate = 2.2f
    val scroll = t * rate * (sw + gap)
    val first = floor(scroll / (sw + gap)).toInt()
    c.save()
    c.clipRect(0f, top - u * 4f, w, h * 0.78f)
    for (k in first - 1..first + 8) {
        val x = w * 0.05f + k * (sw + gap) - scroll
        if (x > w || x + sw < 0f) continue
        val frame = k / 2
        val repeat = k % 2 == 1
        if (repeat && after) {
            stroke.color = 0x40FFFFFF
            stroke.strokeWidth = u * 0.6f
            stroke.strokeCap = Paint.Cap.BUTT
            Dg.dashedRect(c, x, top, x + sw, bot, 0x40FFFFFF, u * 0.6f, u * 2f, 0f)
            stroke.strokeCap = Paint.Cap.ROUND
        } else {
            slotPicture(c, x, top, x + sw, bot, frame, if (repeat) 0.45f else 0f)
            Dg.rrs(c, x, top, x + sw, bot, (bot - top) * 0.12f, if (repeat) alpha(INK, 0.3f) else TEAL, u * 0.7f)
            EmuKit.label(c, EmuKit.num(frame % 100), x + sw / 2f, bot + u * 6f, u * 7f, if (repeat) MUTED else INK)
            // GPU work to present it.
            EmuKit.block(c, x + sw * 0.2f, h * 0.7f, x + sw * 0.8f, h * 0.75f, AMBER, u)
            if (repeat) EmuKit.loopArrow(c, x + sw * 0.82f, top + u * 5f, u * 3f, INK, t * 0.6f, u)
        }
    }
    c.restore()
    Dg.meter(c, w * 0.06f, h * 0.9f, w * 0.94f, u, "GPU", if (after) 0.24f else 0.38f, if (after) TEAL else AMBER)
}

/**
 * Skip EFB access from CPU: the game reads the EFB pixel under the sun to know whether it is visible, so the
 * lens flare hides when a cloud passes. Off does those reads (the CPU waits on the GPU); On skips them, runs
 * faster, and the flare never shows.
 */
internal val dgSkipEfbAccess = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = Dg.u(h)
    GcWorld.draw(c, 0f, 0f, w, h, t, sunCloud = true, hud = false)
    val sx = GcWorld.sunX(0f, w, h)
    val sy = GcWorld.sunY(0f, h)
    val sr = GcWorld.sunR(h)
    val cpuX = w * 0.88f
    val cpuY = h * 0.8f
    if (!after) {
        val vis = 1f - GcWorld.sunCover(t)
        flare(c, w, h, sx, sy, sr, vis)
        Dg.link(c, sx, sy + sr * 1.4f, cpuX - u * 2f, cpuY - u * 8f, t, AMBER, u, 0.9f, packets = 2)
        stroke.color = AMBER
        stroke.strokeWidth = u * 0.7f
        c.drawCircle(sx, sy, sr * 1.35f, stroke)
        c.drawLine(sx - sr * 1.9f, sy, sx - sr * 1.35f, sy, stroke)
        c.drawLine(sx + sr * 1.35f, sy, sx + sr * 1.9f, sy, stroke)
        EmuKit.chip(c, cpuX, cpuY, u * 13f, AMBER, "CPU", u)
        fps(c, w * 0.18f, h * 0.88f, u, "52", false)
    } else {
        EmuKit.chip(c, cpuX, cpuY, u * 13f, MUTED, "CPU", u, 0.3f)
        fps(c, w * 0.18f, h * 0.88f, u, "60", true)
    }
}

/** A lens flare from the sun towards and past the centre, at strength [k]. */
private fun flare(c: Canvas, w: Float, h: Float, sx: Float, sy: Float, sr: Float, k: Float) {
    if (k < 0.02f) return
    val cx = w / 2f
    val cy = h / 2f
    fill.style = Paint.Style.FILL
    // Streak and star on the sun.
    fill.color = alpha(0xFFFFF4D6.toInt(), 0.5f * k)
    c.drawRect(sx - sr * 7f, sy - sr * 0.08f, sx + sr * 7f, sy + sr * 0.08f, fill)
    EmuKit.glow(c, sx, sy, sr * 1.1f, alpha(0xFFFFF4D6.toInt(), k), k)
    val ghosts = floatArrayOf(0.55f, 0.18f, 1.0f, 0.09f, 1.35f, 0.26f, 1.75f, 0.13f)
    val colors = intArrayOf(0xFFFFC56B.toInt(), 0xFF7FD6C8.toInt(), 0xFFFFE6A0.toInt(), 0xFF6FB4E8.toInt())
    var i = 0
    while (i < ghosts.size) {
        val f = ghosts[i]
        val gx = sx + (cx - sx) * f * 1.2f
        val gy = sy + (cy - sy) * f * 1.2f
        fill.color = alpha(colors[i / 2], 0.28f * k)
        c.drawCircle(gx, gy, h * ghosts[i + 1] * 0.55f, fill)
        i += 2
    }
}

/**
 * Save texture cache to state: a save state is loaded (the card with its size) and the game goes on. The
 * rear-view mirror is made from an EFB copy: Off leaves it out of the state, so it is empty static until the
 * game redraws it; On stores it (a bigger state) and the mirror is right at once.
 */
internal val dgSaveTextureCache = PreviewDrawer { c, w, h, t, after, scene, d ->
    val u = Dg.u(h)
    val cycle = 4.4f
    val p = Dg.frac(t / cycle) * cycle
    val main = GfxShots.full.get(scene, w, h, t)
    Dg.bitmap(c, main, 0f, 0f, w, h, GfxKit.smooth)
    val missing = !after && p < 2.6f
    dgMirror(c, w, h, d, main, GfxKit.smooth)
    if (missing) {
        val k = 1f - Dg.smooth(2.3f, 2.6f, p)
        GfxKit.rect.set(w * MIRROR_L, h * MIRROR_T, w * MIRROR_R, h * MIRROR_B)
        c.save()
        Dg.clipRound(c, GfxKit.rect.left, GfxKit.rect.top, GfxKit.rect.right, GfxKit.rect.bottom, h * 0.06f)
        fill.color = alpha(0xFF06090D.toInt(), k)
        c.drawRect(GfxKit.rect, fill)
        if (k > 0.5f) GfxGlitch.static(c, GfxKit.rect, t, d, 60)
        c.restore()
    }
    // Loading the state: the picture dims and the state card drops in.
    val load = Dg.window(p, 0f, 0.05f, 0.75f, 1.05f)
    if (load > 0.01f) {
        fill.color = alpha(0xFF000000.toInt(), 0.55f * load)
        c.drawRect(0f, 0f, w, h, fill)
        val cw = w * 0.42f
        val ch = h * 0.5f
        val cx = w / 2f
        val cy = h * 0.55f + (1f - Dg.smooth(0f, 0.3f, p)) * h * 0.2f
        c.saveLayerAlpha(0f, 0f, w, h, (255 * load).toInt())
        Dg.rr(c, cx - cw / 2f, cy - ch / 2f, cx + cw / 2f, cy + ch / 2f, u * 3f, 0xF00B121B.toInt())
        Dg.rrs(c, cx - cw / 2f, cy - ch / 2f, cx + cw / 2f, cy + ch / 2f, u * 3f, alpha(TEAL, 0.7f), u * 0.7f)
        val il = cx - cw / 2f + u * 3f
        val ir = cx + cw / 2f - u * 3f
        val it = cy - ch / 2f + u * 3f
        val ib = cy + ch / 2f - u * 13f
        picture(c, main, il, it, ir, ib, u * 2f)
        AudioAppKit.dp = d
        AudioAppKit.saveLoad(c, il + u * 5f, ib + u * 6.5f, u * 8f, INK, save = false)
        EmuKit.label(c, if (after) "26 MB" else "9 MB", ir, ib + u * 6.5f, u * 8f, if (after) AMBER else TEAL, Paint.Align.RIGHT)
        c.restore()
    }
}

/** An in-game rear-view mirror at the top centre, filled from an EFB copy of the picture. */
private const val MIRROR_L = 0.27f
private const val MIRROR_R = 0.73f
private const val MIRROR_T = 0.06f
private const val MIRROR_B = 0.38f

internal fun dgMirror(c: Canvas, w: Float, h: Float, d: Float, b: Bitmap, paint: Paint) {
    val l = w * MIRROR_L
    val r = w * MIRROR_R
    val top = h * MIRROR_T
    val bt = h * MIRROR_B
    val rad = h * 0.06f
    Dg.rr(c, w / 2f - h * 0.012f, 0f, w / 2f + h * 0.012f, top + h * 0.02f, h * 0.01f, 0xFF20262F.toInt())
    Dg.rr(c, l - h * 0.016f, top - h * 0.016f, r + h * 0.016f, bt + h * 0.016f, rad * 1.2f, 0xFF1A1F27.toInt())
    c.save()
    Dg.clipRound(c, l, top, r, bt, rad)
    GfxKit.src.set((b.width * 0.1f).toInt(), (b.height * 0.32f).toInt(), (b.width * 0.9f).toInt(), (b.height * 0.86f).toInt())
    c.scale(-1f, 1f, w / 2f, 0f)
    GfxKit.dst.set(l, top, r, bt)
    c.drawBitmap(b, GfxKit.src, GfxKit.dst, paint)
    c.restore()
    c.save()
    Dg.clipRound(c, l, top, r, bt, rad)
    GfxKit.path.reset()
    GfxKit.path.moveTo(l + (r - l) * 0.55f, top)
    GfxKit.path.lineTo(l + (r - l) * 0.68f, top)
    GfxKit.path.lineTo(l + (r - l) * 0.5f, bt)
    GfxKit.path.lineTo(l + (r - l) * 0.37f, bt)
    GfxKit.path.close()
    fill.color = 0x1FFFFFFF
    c.drawPath(GfxKit.path, fill)
    c.restore()
    Dg.rrs(c, l, top, r, bt, rad, 0xFF9AA6B5.toInt(), 1.4f * d)
}

/* ---------------------------------------------------------------- texture cache accuracy */

private var waterBmp: Bitmap? = null
private var waterPx = IntArray(0)
private const val WATER_W = 64
private const val WATER_H = 36
private const val TILE = 8

private fun waterColor(x: Int, y: Int, phase: Float): Int {
    val flow = y * 0.16f - phase * 3.2f + sin(x * 0.45f) * 0.8f + sin(x * 0.13f + 1.7f) * 1.4f
    val s = 0.5f + 0.5f * sin(flow * 2.1f)
    val s2 = 0.5f + 0.5f * sin(flow * 5.3f + x * 0.9f)
    val foam = Dg.smooth(0.8f, 0.97f, s * 0.6f + s2 * 0.4f)
    return EmuKit.mix(EmuKit.mix(0xFF0F4C6E.toInt(), 0xFF2A8BB0.toInt(), s), 0xFFE8F6FA.toInt(), foam)
}

/**
 * Texture cache accuracy: a waterfall texture the game rewrites every frame. Safe checks all of it and every
 * tile flows (more CPU); Fast checks less, so some tiles keep stale pictures and the flow breaks into blocks.
 */
internal val dgTextureCacheAccuracy = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = Dg.u(h)
    EmuKit.backdrop(c, w, h)
    var b = waterBmp
    if (b == null) {
        b = Bitmap.createBitmap(WATER_W, WATER_H, Bitmap.Config.ARGB_8888)
        waterBmp = b
    }
    if (waterPx.size < WATER_W * WATER_H) waterPx = IntArray(WATER_W * WATER_H)
    val step = floor(t * 3f).toInt()
    for (ty in 0 until WATER_H / TILE + 1) for (tx in 0 until WATER_W / TILE) {
        val stale = after && GfxKit.hash(tx * 7 + ty * 29 + step * 13) < 0.42f
        val phase = if (stale) step / 3f - 0.35f * GfxKit.hash(tx + ty * 5) else t
        for (y in ty * TILE until min(WATER_H, (ty + 1) * TILE)) for (x in tx * TILE until (tx + 1) * TILE) {
            waterPx[y * WATER_W + x] = waterColor(x, y, phase)
        }
    }
    b.setPixels(waterPx, 0, WATER_W, 0, 0, WATER_W, WATER_H)
    // A stone basin frame around the texture.
    val l = w * 0.08f
    val r = w * 0.92f
    val top = h * 0.06f
    val bt = h * 0.7f
    Dg.rr(c, l - u * 3f, top - u * 3f, r + u * 3f, bt + u * 3f, u * 4f, 0xFF7C756A.toInt())
    Dg.rrs(c, l - u * 3f, top - u * 3f, r + u * 3f, bt + u * 3f, u * 4f, 0xFFA59D8E.toInt(), u * 0.8f)
    picture(c, b, l, top, r, bt, u * 2f)
    Dg.rr(c, w * 0.05f, h * 0.8f, w * 0.95f, h * 0.96f, u * 3f, 0xCC0B121B.toInt())
    Dg.meter(c, w * 0.09f, h * 0.88f, w * 0.91f, u, "CPU", if (after) 0.34f else 0.72f, if (after) TEAL else AMBER)
}

/* ---------------------------------------------------------------- GPU texture decoding */

/** The console texture as stored: 4×4 blocks with a couple of colours each (compressed). */
private fun encoded(c: Canvas, l: Float, t: Float, r: Float, b: Float, time: Float) {
    val n = 6
    val cw = (r - l) / n
    val ch = (b - t) / n
    val shift = floor(time * 4f).toInt()
    for (j in 0 until n) for (i in 0 until n) {
        val k = GfxKit.hash(i * 11 + j * 37 + (if ((i + j + shift) % 7 == 0) shift else 0))
        fill.color = EmuKit.mix(EmuKit.mix(0xFF6D675C.toInt(), 0xFF9A8F7B.toInt(), k), 0xFF4F7A36.toInt(), GfxKit.hash(i * 3 + j) * 0.5f)
        c.drawRect(l + i * cw, t + j * ch, l + (i + 1) * cw - 1f, t + (j + 1) * ch - 1f, fill)
    }
}

/**
 * GPU texture decoding: textures arrive in the console's compressed tile format and must be decoded. Off
 * decodes them on the CPU (CPU near its limit); On hands decoding to the GPU, which takes on more load.
 */
internal val dgGpuTextureDecoding = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = Dg.u(h)
    EmuKit.backdrop(c, w, h)
    val hdr = Dg.nodeHeader(u)
    val top = h * 0.06f
    val bt = h * 0.56f
    Dg.node(c, w * 0.03f, top, w * 0.31f, bt, "RAM", AMBER, u)
    encoded(c, w * 0.03f + u * 3f, top + hdr, w * 0.31f - u * 3f, bt - u * 3f, t)
    Dg.node(c, w * 0.69f, top, w * 0.97f, bt, "TEX", TEAL, u)
    picture(c, DgTextures.hi, w * 0.69f + u * 3f, top + hdr, w * 0.97f - u * 3f, bt - u * 3f, u * 1.5f)
    val cx = w * 0.5f
    val cy = (top + bt) / 2f + u * 2f
    val busy = 0.6f + 0.4f * sin(t * 6f)
    EmuKit.glow(c, cx, cy, u * 9f, alpha(if (after) TEAL else CORAL, 0.35f * busy), busy)
    if (after) GfxIcons.chip(c, cx, cy, u * 16f, TEAL, gpu = true, spin = t * 9f)
    else EmuKit.chip(c, cx, cy, u * 15f, AMBER, "CPU", u)
    Dg.link(c, w * 0.31f + u * 1.5f, cy, cx - u * 13f, cy, t, AMBER, u, 1.2f, packets = 2)
    Dg.link(c, cx + u * 13f, cy, w * 0.69f - u * 1.5f, cy, t + 0.5f, TEAL, u, 1.2f, packets = 2)
    Dg.rr(c, w * 0.03f, h * 0.64f, w * 0.97f, h * 0.96f, u * 3f, 0xCC0B121B.toInt())
    Dg.meter(c, w * 0.07f, h * 0.73f, w * 0.93f, u, "CPU", if (after) 0.41f else 0.86f, if (after) TEAL else CORAL)
    Dg.meter(c, w * 0.07f, h * 0.87f, w * 0.93f, u, "GPU", if (after) 0.58f else 0.36f, if (after) AMBER else TEAL)
}

/* ---------------------------------------------------------------- graphics backend */

private val raceScene = MiniScene().apply { style = SceneStyle.Race }
private val rpgScene = MiniScene().apply { style = SceneStyle.Rpg }
private val backendFps = arrayOf(arrayOf("60", "47"), arrayOf("51", "60"))

/**
 * Graphics backend: two games in turn on Vulkan and on OpenGL. In the first Vulkan is ahead, in the second
 * OpenGL is: neither backend is fastest everywhere.
 */
internal val dgGraphicsBackend = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = Dg.u(h)
    val cycle = 7f
    val p = Dg.frac(t / cycle) * cycle
    val second = p >= cycle / 2f
    // Cross-fade between the two games around each switch.
    val a = if (second) rpgScene else raceScene
    val bScene = if (second) raceScene else rpgScene
    a.draw(c, w, h, t, GfxKit.PLAIN)
    val fadeOut = if (second) Dg.smooth(cycle - 0.35f, cycle, p) else Dg.smooth(cycle / 2f - 0.35f, cycle / 2f, p)
    if (fadeOut > 0.01f) {
        c.saveLayerAlpha(0f, 0f, w, h, (255 * fadeOut).toInt())
        bScene.draw(c, w, h, t, GfxKit.PLAIN)
        c.restore()
    }
    val game = if (second) 1 else 0
    val side = if (after) 1 else 0
    val value = backendFps[side][game]
    val good = value == "60"
    // Which game is running: a disc with its number.
    GfxIcons.plate(c, w * 0.04f + u * 11f, h * 0.06f + u * 8f, u * 11f, u * 8f, u * 0.6f)
    GfxIcons.disc(c, w * 0.04f + u * 6.5f, h * 0.06f + u * 8f, u * 5f, TEAL)
    EmuKit.label(c, if (second) "2" else "1", w * 0.04f + u * 16f, h * 0.06f + u * 8f, u * 9f, INK)
    EmuKit.readout(c, w * 0.96f - u * 14f, h * 0.06f + u * 8f, value, "fps", if (good) GREEN else AMBER, u, 9f)
}
