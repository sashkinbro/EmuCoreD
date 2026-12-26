// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Bitmap
import android.graphics.BitmapShader
import android.graphics.Canvas
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Shader
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin
import kotlin.math.sqrt

/*
 * 3DS graphics previews: hardware shaders, shader JIT, accurate multiplication, the shader cache, VSync,
 * duplicate frames, texture filters and sampling, custom texture packs and texture dumping.
 */

/** The 3DS upper screen as large as fits in [w] x [h] at [k] of the height, centred. */
private fun bigTop(w: Float, h: Float, k: Float = 0.8f): RectF {
    val th = min(h * k, w * 0.86f * Hh.TOP_H / Hh.TOP_W)
    val tw = th * Hh.TOP_W / Hh.TOP_H
    return RectF(w / 2f - tw / 2f, h / 2f - th / 2f, w / 2f + tw / 2f, h / 2f + th / 2f)
}

// -------------------------------------------------------------------------------------------------
// A shaded low-poly ball: the 3D model the shader previews process.
// -------------------------------------------------------------------------------------------------

private object Ball {
    const val RINGS = 7
    const val SEG = 12
    private val vx = FloatArray((RINGS + 1) * SEG)
    private val vy = FloatArray((RINGS + 1) * SEG)
    private val vz = FloatArray((RINGS + 1) * SEG)
    private val px = FloatArray((RINGS + 1) * SEG)
    private val py = FloatArray((RINGS + 1) * SEG)
    private val pz = FloatArray((RINGS + 1) * SEG)
    private val path = android.graphics.Path()
    const val FACES = RINGS * SEG

    init {
        for (i in 0..RINGS) {
            val lat = -PI / 2.0 + PI * i / RINGS
            for (j in 0 until SEG) {
                val lon = 2.0 * PI * j / SEG
                val k = i * SEG + j
                vx[k] = (cos(lat) * cos(lon)).toFloat()
                vy[k] = sin(lat).toFloat()
                vz[k] = (cos(lat) * sin(lon)).toFloat()
            }
        }
    }

    /** Draws the ball at (cx, cy) with radius [r], turned by [ang]; only the first [done] share of faces is shaded. */
    fun draw(c: Canvas, cx: Float, cy: Float, r: Float, ang: Float, done: Float, color: Int) {
        val ca = cos(ang)
        val sa = sin(ang)
        val tilt = 0.42f
        val ct = cos(tilt)
        val st = sin(tilt)
        for (k in vx.indices) {
            val x1 = vx[k] * ca - vz[k] * sa
            val z1 = vx[k] * sa + vz[k] * ca
            val y2 = vy[k] * ct - z1 * st
            val z2 = vy[k] * st + z1 * ct
            px[k] = cx + x1 * r
            py[k] = cy - y2 * r
            pz[k] = z2
        }
        // Shadow under it.
        Ck.fill.color = 0x40000000
        Hh.r.set(cx - r * 0.9f, cy + r * 1.02f, cx + r * 0.9f, cy + r * 1.22f)
        c.drawOval(Hh.r, Ck.fill)
        val lx = -0.45f
        val ly = 0.6f
        val lz = 0.66f
        val shaded = (done * FACES).toInt()
        for (i in 0 until RINGS) for (j in 0 until SEG) {
            val a = i * SEG + j
            val b = i * SEG + (j + 1) % SEG
            val cc = (i + 1) * SEG + (j + 1) % SEG
            val d = (i + 1) * SEG + j
            // Facing: the average depth of the face's corners.
            val nz = (pz[a] + pz[b] + pz[cc] + pz[d]) / 4f
            if (nz < -0.05f) continue
            path.reset()
            path.moveTo(px[a], py[a]); path.lineTo(px[b], py[b]); path.lineTo(px[cc], py[cc]); path.lineTo(px[d], py[d]); path.close()
            val face = (RINGS - 1 - i) * SEG + j
            if (face < shaded) {
                // Lighting from the face's world normal (sphere: the centre direction).
                val nxw = (vx[a] + vx[cc]) / 2f
                val nyw = (vy[a] + vy[cc]) / 2f
                val nzw = (vz[a] + vz[cc]) / 2f
                val x1 = nxw * ca - nzw * sa
                val z1 = nxw * sa + nzw * ca
                val y2 = nyw * ct - z1 * st
                val z2 = nyw * st + z1 * ct
                val len = sqrt(x1 * x1 + y2 * y2 + z2 * z2).coerceAtLeast(0.001f)
                val light = ((x1 * lx + y2 * ly + z2 * lz) / len).coerceIn(0f, 1f)
                Ck.fill.color = MiniScene.mix(MiniScene.mix(color, 0xFF0A1420.toInt(), 0.7f), MiniScene.mix(color, 0xFFFFFFFF.toInt(), 0.25f), 0.15f + 0.85f * light)
                c.drawPath(path, Ck.fill)
                Ck.stroke.color = 0x22000000
            } else {
                Ck.stroke.color = Ck.alpha(color, 0.45f)
            }
            Ck.stroke.strokeWidth = Ck.d
            c.drawPath(path, Ck.stroke)
        }
    }
}

/** A dark screen with the ball in it; [done] is the share of faces already processed. */
private fun ballScreen(c: Canvas, box: RectF, ang: Float, done: Float, color: Int) {
    Hh.bezel(c, box)
    Ck.fill.color = 0xFF101B28.toInt()
    c.drawRect(box, Ck.fill)
    Ck.fill.color = 0xFF17293B.toInt()
    c.drawRect(box.left, box.top + box.height() * 0.72f, box.right, box.bottom, Ck.fill)
    Ball.draw(c, box.centerX(), box.top + box.height() * 0.44f, box.height() * 0.3f, ang, done, color)
}

/**
 * Hardware shaders: the 3D model's vertices go through the CPU one after another (the model fills in slowly,
 * the frame rate is low) or through the GPU all at once (fully shaded, smooth).
 */
internal val n3dsHwShaderDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val sh = h * 0.62f
    val sw = sh * Hh.TOP_W / Hh.TOP_H
    val box = RectF(w - w * 0.05f - sw, h / 2f - sh / 2f, w - w * 0.05f, h / 2f + sh / 2f)
    val ang = if (after) t * 0.9f else floor(t * 5f) / 5f * 0.9f
    val done = if (after) 1f else Ck.frac(t / 2.6f)
    ballScreen(c, box, ang, done, Ck.TEAL)
    Hh.cornerTag(c, box, if (after) "60 fps" else "18 fps", if (after) Ck.GREEN else Ck.AMBER, right = true)
    val cx = box.left / 2f
    val cy = h / 2f
    val size = min(h * 0.22f, box.left * 0.5f)
    val color = if (after) Ck.TEAL else Ck.AMBER
    GfxIcons.chip(c, cx, cy, size, color, gpu = after, spin = t * 8f)
    Ck.label(c, if (after) "GPU" else "CPU", cx, cy + size * 0.95f, max(8f * Ck.d, size * 0.3f), color)
    // Vertices travelling to the screen: one at a time, or a wide stream.
    val x1 = cx + size * 0.8f
    val x2 = box.left - 4f * Ck.d
    val lanes = if (after) 3 else 1
    for (i in 0 until lanes) {
        val ly = cy + (i - (lanes - 1) / 2f) * h * 0.08f
        for (j in 0 until (if (after) 3 else 1)) {
            Hh.packet(c, x1, ly, x2, ly, Ck.frac(t * (if (after) 0.9f else 0.45f) + j / 3f + i * 0.17f), 2.6f * Ck.d, color)
        }
    }
}

private val PICA_OPS = arrayOf("DP4", "DP4", "MUL", "MAD", "MOV")

/**
 * Shader JIT: the 3DS shader program is read one instruction at a time for every vertex (a cursor steps
 * through it, the model updates in jerks) or compiled once into a native block that runs straight through.
 */
internal val n3dsShaderJitDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val sh = h * 0.56f
    val sw = sh * Hh.TOP_W / Hh.TOP_H
    val box = RectF(w - w * 0.05f - sw, h / 2f - sh / 2f, w - w * 0.05f, h / 2f + sh / 2f)
    val ang = if (after) t * 0.9f else floor(t * 4f) / 4f * 0.9f
    ballScreen(c, box, ang, 1f, Ck.BLUE)
    Hh.cornerTag(c, box, if (after) "60 fps" else "24 fps", if (after) Ck.GREEN else Ck.AMBER, right = true)
    // The program card.
    val l = w * 0.05f
    val r = box.left - w * 0.07f
    val top = h * 0.14f
    val bottom = h * 0.86f
    Ck.card(c, l, top, r, bottom, 8f * Ck.d)
    val n = PICA_OPS.size
    val lh = (bottom - top - 12f * Ck.d) / n
    val ts = min(lh * 0.5f, 11f * Ck.d)
    val step = floor(t * 5f).toInt() % n
    if (after) {
        // One compiled block around the whole program.
        val glow = 0.6f + 0.4f * sin(t * 4f)
        Hh.r.set(l + 5f * Ck.d, top + 5f * Ck.d, r - 5f * Ck.d, bottom - 5f * Ck.d)
        Ck.fill.color = Ck.alpha(Ck.AMBER, 0.14f + 0.08f * glow)
        c.drawRoundRect(Hh.r, 6f * Ck.d, 6f * Ck.d, Ck.fill)
        Ck.stroke.color = Ck.alpha(Ck.AMBER, 0.8f)
        Ck.stroke.strokeWidth = 1.6f * Ck.d
        c.drawRoundRect(Hh.r, 6f * Ck.d, 6f * Ck.d, Ck.stroke)
    }
    for (i in 0 until n) {
        val y = top + 6f * Ck.d + lh * (i + 0.5f)
        val cur = !after && i == step
        if (cur) {
            Hh.r.set(l + 4f * Ck.d, y - lh * 0.42f, r - 4f * Ck.d, y + lh * 0.42f)
            Ck.fill.color = Ck.alpha(Ck.TEAL, 0.22f)
            c.drawRoundRect(Hh.r, 4f * Ck.d, 4f * Ck.d, Ck.fill)
            Ck.arrowHead(c, l + 9f * Ck.d, y, 4f * Ck.d, 0f, Ck.TEAL)
        }
        val color = when {
            after -> Ck.AMBER
            cur -> Ck.INK
            else -> Ck.MUTED
        }
        Ck.label(c, PICA_OPS[i], l + 16f * Ck.d, y, ts, color, Paint.Align.LEFT)
        // Operand bars.
        Ck.fill.color = Ck.alpha(color, 0.45f)
        val bx = l + 16f * Ck.d + ts * 2.4f
        Hh.r.set(bx, y - ts * 0.18f, bx + (r - bx - 8f * Ck.d) * (0.45f + 0.4f * Hh.hash(i * 7)), y + ts * 0.18f)
        if (Hh.r.width() > 0f) c.drawRoundRect(Hh.r, ts * 0.18f, ts * 0.18f, Ck.fill)
    }
    // Output to the screen.
    val color = if (after) Ck.AMBER else Ck.TEAL
    for (j in 0 until (if (after) 3 else 1)) {
        Hh.packet(c, r + 3f * Ck.d, h / 2f, box.left - 3f * Ck.d, h / 2f, Ck.frac(t * (if (after) 1f else 0.4f) + j / 3f), 2.6f * Ck.d, color)
    }
}

/**
 * Accurate multiplication: without it some lighting comes out wrong, black specks and blotches on the lit
 * hero and road; with it the picture is clean. Same picture, compared with the divider.
 */
internal val n3dsAccurateMulDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val top = bigTop(w, h)
    Hh.bezel(c, top)
    Hh.world(c, top, t)
    if (after) return@PreviewDrawer
    c.save()
    c.clipRect(top)
    val tw = top.width()
    val th = top.height()
    val frame = floor(t * 8f).toInt()
    val s = th * 0.022f
    Ck.fill.color = 0xFF05070A.toInt()
    // Specks on the hero (centre bottom) and on the sunlit road.
    val heroX = top.left + tw * 0.5f
    val heroY = top.bottom - th * 0.06f - th * 0.2f * 0.5f
    for (i in 0 until 34) {
        val a = Hh.hash(i * 3 + frame * 17)
        val b = Hh.hash(i * 5 + frame * 29 + 1)
        val x: Float
        val y: Float
        if (i < 16) {
            x = heroX + (a - 0.5f) * th * 0.22f
            y = heroY + (b - 0.5f) * th * 0.24f
        } else {
            x = top.left + tw * (0.25f + 0.5f * a)
            y = top.top + th * (0.5f + 0.45f * b)
        }
        val k = 0.6f + Hh.hash(i + frame) * 1.2f
        c.drawRect(x, y, x + s * k, y + s * k, Ck.fill)
    }
    // A few blotches where whole patches of a lit surface turn black.
    for (i in 0 until 3) {
        val a = Hh.hash(i * 11 + (frame / 3) * 7)
        val b = Hh.hash(i * 13 + (frame / 3) * 5)
        val x = top.left + tw * (0.15f + 0.7f * a)
        val y = top.top + th * (0.55f + 0.3f * b)
        Hh.r.set(x, y, x + th * 0.09f, y + th * 0.035f)
        c.drawRect(Hh.r, Ck.fill)
    }
    c.restore()
}

/**
 * Disk shader cache: a frame-time graph over two launches of the game. The first launch stutters while
 * shaders compile either way; without the cache the second launch stutters again, with it the shaders
 * come back from storage and the line stays flat.
 */
internal val n3dsShaderCacheDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val l = w * 0.05f
    val r = w * 0.95f
    val top = h * 0.12f
    val bottom = h * 0.88f
    Ck.card(c, l, top, r, bottom, 10f * Ck.d)
    val gl = l + 10f * Ck.d
    val gr = r - 10f * Ck.d
    val base = bottom - (bottom - top) * 0.22f
    val head = top + 16f * Ck.d
    val mid = (gl + gr) / 2f
    // Run headers: a play mark with the run number.
    for (run in 0 until 2) {
        val x = if (run == 0) gl + 10f * Ck.d else mid + 10f * Ck.d
        Ck.fill.color = Ck.alpha(Ck.INK, 0.8f)
        Ck.path.reset()
        Ck.path.moveTo(x - 4f * Ck.d, head - 5f * Ck.d)
        Ck.path.lineTo(x + 5f * Ck.d, head)
        Ck.path.lineTo(x - 4f * Ck.d, head + 5f * Ck.d)
        Ck.path.close()
        c.drawPath(Ck.path, Ck.fill)
        Ck.label(c, if (run == 0) "1" else "2", x + 13f * Ck.d, head, 11f * Ck.d, Ck.INK)
    }
    Ck.stroke.color = 0x30FFFFFF
    Ck.stroke.strokeWidth = Ck.d
    Ck.stroke.pathEffect = Ck.dashed()
    c.drawLine(mid, top + 6f * Ck.d, mid, bottom - 6f * Ck.d, Ck.stroke)
    Ck.stroke.pathEffect = null
    // The disk.
    GfxIcons.database(c, gr - 12f * Ck.d, head, 16f * Ck.d, if (after) Ck.TEAL else Ck.MUTED)
    if (!after) Ck.ban(c, gr - 4f * Ck.d, head + 6f * Ck.d, 5.5f * Ck.d, Ck.RED)
    // The graph so far, drawn up to the sweep.
    val p = Ck.frac(t / 6f)
    val cursor = gl + (gr - gl) * p
    val spikes = floatArrayOf(0.08f, 0.2f, 0.33f, 0.43f)
    val amps = floatArrayOf(0.9f, 0.6f, 1f, 0.7f)
    val maxH = (base - head) * 0.8f
    Ck.path.reset()
    val n = 120
    var moved = false
    for (i in 0..n) {
        val u = i / n.toFloat()
        val x = gl + (gr - gl) * u
        if (x > cursor) break
        var v = 0.06f + 0.03f * sin(u * 70f)
        for (k in spikes.indices) {
            val d1 = (u - spikes[k]) / 0.012f
            v += amps[k] * kotlin.math.exp(-d1 * d1)
            if (!after) {
                val d2 = (u - spikes[k] - 0.5f) / 0.012f
                v += amps[k] * kotlin.math.exp(-d2 * d2)
            }
        }
        val y = base - min(1f, v) * maxH
        if (!moved) { Ck.path.moveTo(x, y); moved = true } else Ck.path.lineTo(x, y)
    }
    Ck.stroke.color = Ck.alpha(if (after) Ck.GREEN else Ck.AMBER, 0.25f)
    Ck.stroke.strokeWidth = 5f * Ck.d
    c.drawPath(Ck.path, Ck.stroke)
    Ck.stroke.color = if (after) Ck.GREEN else Ck.AMBER
    Ck.stroke.strokeWidth = 2f * Ck.d
    c.drawPath(Ck.path, Ck.stroke)
    Ck.stroke.color = 0x55FFFFFF
    Ck.stroke.strokeWidth = Ck.d
    c.drawLine(cursor, head + 10f * Ck.d, cursor, bottom - 6f * Ck.d, Ck.stroke)
    // With the cache: shaders saved during run 1 fly to the disk, and come back at the start of run 2.
    if (after) {
        for (k in spikes.indices) {
            val since = (p - spikes[k]) / 0.08f
            if (since in 0f..1f) {
                val sx = gl + (gr - gl) * spikes[k]
                Hh.packet(c, sx, base - maxH * amps[k], gr - 12f * Ck.d, head, since, 3f * Ck.d, Ck.TEAL)
            }
        }
        val back = (p - 0.5f) / 0.1f
        if (back in 0f..1f) {
            for (j in 0 until 3) {
                val q = back * 1.4f - j * 0.2f
                if (q in 0f..1f) Hh.packet(c, gr - 12f * Ck.d, head, mid + 8f * Ck.d, base - 6f * Ck.d, q, 3f * Ck.d, Ck.TEAL)
            }
        }
    }
}

/** Fence posts rushing past in the foreground, for the tearing picture. */
private fun posts(c: Canvas, box: RectF, t: Float) {
    c.save()
    c.clipRect(box)
    val th = box.height()
    for (i in 0 until 5) {
        val x = box.left + (Hh.frac(i / 5f - t * 0.9f)) * (box.width() + th * 0.2f) - th * 0.1f
        Ck.fill.color = 0xFF5A3D27.toInt()
        c.drawRect(x, box.top + th * 0.38f, x + th * 0.07f, box.bottom, Ck.fill)
        Ck.fill.color = 0xFF7A5536.toInt()
        c.drawRect(x, box.top + th * 0.38f, x + th * 0.025f, box.bottom, Ck.fill)
    }
    Ck.fill.color = 0xFF6B4A30.toInt()
    c.drawRect(box.left, box.top + th * 0.5f, box.right, box.top + th * 0.54f, Ck.fill)
    c.restore()
}

/** VSync: posts rushing past on the 3DS screen tear apart where a new frame replaces the old one mid-scan. */
internal val n3dsVsyncDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val top = bigTop(w, h)
    Hh.bezel(c, top)
    Hh.world(c, top, t)
    if (after) {
        posts(c, top, t)
    } else {
        val tear = top.top + top.height() * (0.3f + 0.6f * Hh.frac(t * 0.7f))
        c.save(); c.clipRect(top.left, top.top, top.right, tear)
        posts(c, top, t)
        c.restore()
        c.save(); c.clipRect(top.left, tear, top.right, top.bottom)
        posts(c, top, t - 1f / 7f)
        c.restore()
        Ck.stroke.color = 0x55FF6464
        Ck.stroke.strokeWidth = Ck.d
        c.drawLine(top.left, tear, top.right, tear, Ck.stroke)
    }
}

/**
 * Skip duplicate frames: in a paused scene most frames are copies of the last one. Every frame is still
 * presented (the GPU stays busy), or the copies are skipped and only new pictures reach the screen.
 */
internal val n3dsSkipDuplicatesDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    // The screen with a dialogue: the picture barely changes.
    val sh = h * 0.38f
    val sw = sh * Hh.TOP_W / Hh.TOP_H
    val screen = RectF(w / 2f - sw / 2f, h * 0.06f, w / 2f + sw / 2f, h * 0.06f + sh)
    Hh.bezel(c, screen)
    val beat = floor(t / 1.6f)
    Hh.world(c, screen, 0.4f + beat * 0.25f, coins = false)
    Ck.fill.color = 0xE6101820.toInt()
    Hh.r.set(screen.left + sh * 0.06f, screen.bottom - sh * 0.3f, screen.right - sh * 0.06f, screen.bottom - sh * 0.05f)
    c.drawRoundRect(Hh.r, sh * 0.05f, sh * 0.05f, Ck.fill)
    Ck.fill.color = 0x99EAF0F7.toInt()
    Hh.r.set(screen.left + sh * 0.12f, screen.bottom - sh * 0.22f, screen.left + sw * 0.7f, screen.bottom - sh * 0.18f)
    c.drawRoundRect(Hh.r, sh * 0.02f, sh * 0.02f, Ck.fill)
    // The frame strip sliding left; every 8th frame is new.
    val cell = h * 0.14f
    val gap = cell * 0.28f
    val stripY = h * 0.66f
    val speed = 2.6f
    val shift = Hh.frac(t * speed) * (cell + gap)
    val first = floor(t * speed).toInt()
    val presentX = w / 2f
    var presented = false
    var i = -1
    while (true) {
        val x = presentX - 4 * (cell + gap) + i * (cell + gap) - shift + (cell + gap)
        if (x > w) break
        val idx = first + i
        val fresh = idx % 8 == 0
        Hh.r.set(x - cell / 2f, stripY - cell / 2f, x + cell / 2f, stripY + cell / 2f)
        val skipped = after && !fresh
        Ck.fill.color = when {
            fresh -> 0xFF4B9258.toInt()
            skipped -> 0x1AFFFFFF
            else -> 0xFF35604A.toInt()
        }
        c.drawRoundRect(Hh.r, cell * 0.16f, cell * 0.16f, Ck.fill)
        Ck.stroke.color = if (fresh) Ck.TEAL else 0x33FFFFFF
        Ck.stroke.strokeWidth = Ck.d
        c.drawRoundRect(Hh.r, cell * 0.16f, cell * 0.16f, Ck.stroke)
        if (!skipped) {
            Ck.fill.color = 0x66FFD27A
            c.drawCircle(x + cell * 0.18f, stripY - cell * 0.15f, cell * 0.12f, Ck.fill)
        }
        if (kotlin.math.abs(x - presentX) < (cell + gap) / 2f) presented = !skipped
        i++
    }
    // The present marker under the screen.
    Ck.stroke.color = Ck.alpha(Ck.INK, 0.5f)
    Ck.stroke.strokeWidth = 1.4f * Ck.d
    Hh.r.set(presentX - cell * 0.62f, stripY - cell * 0.62f, presentX + cell * 0.62f, stripY + cell * 0.62f)
    c.drawRoundRect(Hh.r, cell * 0.2f, cell * 0.2f, Ck.stroke)
    if (presented) Ck.arrow(c, presentX, stripY - cell * 0.7f, presentX, screen.bottom + 6f * Ck.d, Ck.alpha(Ck.TEAL, 0.9f), 2.2f * Ck.d)
    // The GPU's work.
    val load = if (after) 0.22f + 0.04f * sin(t * 3f) else 0.85f + 0.04f * sin(t * 3f)
    val color = if (after) Ck.GREEN else Ck.AMBER
    val my = h * 0.9f
    GfxIcons.chip(c, w * 0.25f, my, 11f * Ck.d, color, gpu = true, spin = t * (if (after) 3f else 14f))
    GfxIcons.meter(c, w * 0.25f + 14f * Ck.d, my - 2.5f * Ck.d, w * 0.5f - 14f * Ck.d, 5f * Ck.d, load, color)
}

// -------------------------------------------------------------------------------------------------
// Textures.
// -------------------------------------------------------------------------------------------------

/** The pixel-art fruit, as shapes in a unit square: outline, body, shade, highlight, stem and leaf. */
private fun fruitColor(x: Float, y: Float): Int {
    fun inCircle(cx: Float, cy: Float, r: Float) = (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r
    fun inLeaf(o: Float): Boolean {
        val dx = x - 0.66f
        val dy = y - 0.2f
        val a = 0.55f
        val u = dx * cos(a) + dy * sin(a)
        val v = -dx * sin(a) + dy * cos(a)
        return (u * u) / ((0.17f + o) * (0.17f + o)) + (v * v) / ((0.07f + o) * (0.07f + o)) <= 1f
    }
    return when {
        inCircle(0.4f, 0.45f, 0.07f) -> 0xFFFFE3D8.toInt()
        x in 0.47f..0.54f && y in 0.1f..0.3f -> 0xFF6E4A30.toInt()
        inLeaf(0f) -> 0xFF5DBB63.toInt()
        inLeaf(0.03f) -> 0xFF1E4A26.toInt()
        inCircle(0.5f, 0.58f, 0.3f) -> if (inCircle(0.42f, 0.52f, 0.28f)) 0xFFE0524A.toInt() else 0xFFA83532.toInt()
        inCircle(0.5f, 0.58f, 0.335f) -> 0xFF4A1616.toInt()
        else -> 0
    }
}

/** The fruit as smooth shapes, the way an edge-aware upscaler such as xBRZ redraws pixel art. */
private fun fruitSmooth(c: Canvas, l: Float, t: Float, s: Float) {
    fun X(v: Float) = l + v * s
    fun Y(v: Float) = t + v * s
    val f = Ck.fill
    f.color = 0xFF4A1616.toInt(); c.drawCircle(X(0.5f), Y(0.58f), 0.335f * s, f)
    f.color = 0xFFA83532.toInt(); c.drawCircle(X(0.5f), Y(0.58f), 0.3f * s, f)
    c.save()
    Hh.p.reset()
    Hh.p.addCircle(X(0.5f), Y(0.58f), 0.3f * s, android.graphics.Path.Direction.CW)
    c.clipPath(Hh.p)
    f.color = 0xFFE0524A.toInt(); c.drawCircle(X(0.42f), Y(0.52f), 0.28f * s, f)
    c.restore()
    f.color = 0xFFFFE3D8.toInt(); c.drawCircle(X(0.4f), Y(0.45f), 0.07f * s, f)
    f.color = 0xFF6E4A30.toInt(); c.drawRect(X(0.47f), Y(0.1f), X(0.54f), Y(0.3f), f)
    c.save()
    c.rotate(0.55f * 180f / PI.toFloat(), X(0.66f), Y(0.2f))
    f.color = 0xFF1E4A26.toInt(); Hh.r.set(X(0.66f - 0.2f), Y(0.2f - 0.1f), X(0.66f + 0.2f), Y(0.2f + 0.1f)); c.drawOval(Hh.r, f)
    f.color = 0xFF5DBB63.toInt(); Hh.r.set(X(0.66f - 0.17f), Y(0.2f - 0.07f), X(0.66f + 0.17f), Y(0.2f + 0.07f)); c.drawOval(Hh.r, f)
    c.restore()
}

/** A soft two-tone backdrop for texture close-ups. */
private fun closeupBackdrop(c: Canvas, box: RectF) {
    Ck.fill.color = 0xFF2E5A7E.toInt()
    c.drawRect(box, Ck.fill)
    Ck.fill.color = 0xFF3A6A90.toInt()
    val q = box.height() / 4f
    var y = box.top
    var row = 0
    while (y < box.bottom) {
        var x = box.left + (row % 2) * q
        while (x < box.right) {
            c.drawRect(x, y, min(x + q, box.right), min(y + q, box.bottom), Ck.fill)
            x += 2f * q
        }
        y += q
        row++
    }
}

/**
 * Texture filter: a game sprite close up, blocky original pixels (None) or redrawn with smooth curved
 * edges (xBRZ). Same picture, compared with the divider.
 */
internal val n3dsTextureFilterDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val top = bigTop(w, h)
    Hh.bezel(c, top)
    c.save()
    c.clipRect(top)
    closeupBackdrop(c, top)
    val s = top.height() * 0.84f
    val n = 22
    val cellS = s / n
    val bob = sin(t * 1.6f) * top.height() * 0.035f
    val l = top.centerX() - s / 2f
    if (after) {
        fruitSmooth(c, l, top.top + top.height() * 0.08f + bob, s)
    } else {
        val tp = top.top + top.height() * 0.08f + floor(bob / cellS) * cellS
        for (j in 0 until n) for (i in 0 until n) {
            val col = fruitColor((i + 0.5f) / n, (j + 0.5f) / n)
            if (col == 0) continue
            Ck.fill.color = col
            c.drawRect(l + i * cellS, tp + j * cellS, l + (i + 1) * cellS + 0.5f, tp + (j + 1) * cellS + 0.5f, Ck.fill)
        }
    }
    c.restore()
}

/** Generated textures: a coarse 16×16 brick texture and a detailed 64×64 one for the texture-pack preview. */
private object Tex {
    var low: Bitmap? = null
    var high: Bitmap? = null
    var lowShader: BitmapShader? = null
    var highShader: BitmapShader? = null

    fun bricks(size: Int, detail: Boolean): Bitmap {
        val px = IntArray(size * size)
        val rowH = size / 4
        val brickW = size / 2
        for (y in 0 until size) for (x in 0 until size) {
            val row = y / rowH
            val off = if (row % 2 == 0) 0 else brickW / 2
            val bx = (x + off) % brickW
            val by = y % rowH
            val mortar = by == 0 || bx == 0 || (detail && (by == 1 || bx == 1))
            val brick = ((x + off) / brickW) * 7 + row * 3
            var r: Int
            var g: Int
            var b: Int
            if (mortar) {
                r = 0x9A; g = 0x8E; b = 0x7C
            } else {
                val v = Hh.hash(brick) * 0.25f
                r = (0xB4 - v * 90).toInt(); g = (0x66 - v * 40).toInt(); b = (0x46 - v * 30).toInt()
                if (detail) {
                    // Speckles, a lit top edge and a shaded lower edge on each brick.
                    val n = Hh.hash(x * 31 + y * 17) * 0.22f - 0.11f
                    r = (r * (1f + n)).toInt(); g = (g * (1f + n)).toInt(); b = (b * (1f + n)).toInt()
                    if (by == 2) { r += 28; g += 20; b += 14 }
                    if (by == rowH - 1) { r -= 30; g -= 20; b -= 14 }
                    if (Hh.hash(brick * 13 + 5) > 0.7f && bx in 3..8 && by in 4..rowH - 3) { r = 0x5E; g = 0x8A; b = 0x4E }
                }
            }
            px[y * size + x] = (0xFF shl 24) or (r.coerceIn(0, 255) shl 16) or (g.coerceIn(0, 255) shl 8) or b.coerceIn(0, 255)
        }
        return Bitmap.createBitmap(px, size, size, Bitmap.Config.ARGB_8888)
    }

    fun shader(hd: Boolean): BitmapShader {
        if (hd) {
            if (highShader == null) {
                high = bricks(64, true)
                highShader = BitmapShader(high!!, Shader.TileMode.REPEAT, Shader.TileMode.REPEAT)
            }
            return highShader!!
        }
        if (lowShader == null) {
            low = bricks(16, false)
            lowShader = BitmapShader(low!!, Shader.TileMode.REPEAT, Shader.TileMode.REPEAT)
        }
        return lowShader!!
    }
}

private val quadMatrix = Matrix()
private val localMatrix = Matrix()
private val quadSrc = FloatArray(8)
private val quadDst = FloatArray(8)
private val texPaint = Paint(Paint.ANTI_ALIAS_FLAG)

/** Maps [tiles] x [tilesV] repeats of a texture onto the quad (far-left, far-right, near-right, near-left). */
private fun texQuad(c: Canvas, hd: Boolean, dst: FloatArray, tiles: Float, tilesV: Float, scrollV: Float, filtered: Boolean) {
    val size = if (hd) 64f else 16f
    val bw = size * tiles
    val bh = size * tilesV
    quadSrc[0] = 0f; quadSrc[1] = 0f; quadSrc[2] = bw; quadSrc[3] = 0f
    quadSrc[4] = bw; quadSrc[5] = bh; quadSrc[6] = 0f; quadSrc[7] = bh
    for (i in 0 until 8) quadDst[i] = dst[i]
    quadMatrix.setPolyToPoly(quadSrc, 0, quadDst, 0, 4)
    val sh = Tex.shader(hd)
    localMatrix.setTranslate(0f, scrollV * size)
    sh.setLocalMatrix(localMatrix)
    c.save()
    c.concat(quadMatrix)
    texPaint.shader = sh
    texPaint.isFilterBitmap = filtered
    c.drawRect(0f, 0f, bw, bh, texPaint)
    texPaint.shader = null
    c.restore()
}

private val quadPts = FloatArray(8)

/** A brick corridor on the 3DS screen: a back wall and a floor rolling towards the viewer. */
private fun corridor(c: Canvas, box: RectF, t: Float, hd: Boolean, filtered: Boolean) {
    c.save()
    c.clipRect(box)
    val w = box.width()
    val h = box.height()
    val hz = box.top + h * 0.46f
    val cx = box.centerX()
    // Wall, face on: big texels close to the camera.
    quadPts[0] = box.left; quadPts[1] = box.top
    quadPts[2] = box.right; quadPts[3] = box.top
    quadPts[4] = box.right; quadPts[5] = hz
    quadPts[6] = box.left; quadPts[7] = hz
    texQuad(c, hd, quadPts, 2f, 0.7f, 0f, filtered)
    // Floor in perspective.
    quadPts[0] = cx - w * 0.75f; quadPts[1] = hz
    quadPts[2] = cx + w * 0.75f; quadPts[3] = hz
    quadPts[4] = cx + w * 2.4f; quadPts[5] = box.bottom
    quadPts[6] = cx - w * 2.4f; quadPts[7] = box.bottom
    texQuad(c, hd, quadPts, 3.2f, 1.6f, t * 0.6f, filtered)
    Ck.fill.color = 0x33000000
    c.drawRect(box.left, hz, box.right, hz + h * 0.03f, Ck.fill)
    c.restore()
}

/** Texture sampling: the same brick corridor sampled Nearest Neighbor (blocky texels) or Linear (smooth, softer). */
internal val n3dsTextureSamplingDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val top = bigTop(w, h)
    Hh.bezel(c, top)
    corridor(c, top, t, hd = false, filtered = after)
}

/** Custom textures: the game's own coarse bricks, or a texture pack's detailed ones, loaded from a folder. */
internal val n3dsCustomTexturesDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val top = bigTop(w, h)
    Hh.bezel(c, top)
    corridor(c, top, t, hd = after, filtered = true)
    if (after) {
        val s = min(20f * Ck.d, top.height() * 0.16f)
        val x = top.right - 10f * Ck.d - s * 0.6f
        val y = top.top + 6f * Ck.d + s * 0.35f
        GfxIcons.plate(c, x - s * 0.55f, y, s * 1.25f, s * 0.6f, Ck.d)
        Hh.folder(c, x - s * 1.05f, y, s * 0.7f, Ck.AMBER, 0.3f)
        Ck.label(c, "HD", x - s * 0.05f, y, s * 0.45f, Ck.AMBER)
    }
}

/** Dump textures: while the game runs, its textures are copied out as tiles into a folder, the count rising. */
internal val n3dsDumpTexturesDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val sh = h * 0.5f
    val sw = sh * Hh.TOP_W / Hh.TOP_H
    val screen = RectF(w * 0.06f, h / 2f - sh / 2f, w * 0.06f + sw, h / 2f + sh / 2f)
    Hh.bezel(c, screen)
    Hh.world(c, screen, t)
    val fx = w * 0.82f
    val fy = h * 0.56f
    val fs = min(h * 0.3f, w * 0.2f)
    val period = 0.7f
    val count = if (after) 12 + floor(t / period).toInt() else 0
    if (after) {
        for (j in 0 until 3) {
            val p = Hh.frac(t / (period * 3f) + j / 3f)
            val x0 = screen.left + sw * (0.25f + 0.25f * j)
            val y0 = screen.top + sh * (0.3f + 0.2f * j)
            val x = x0 + (fx - x0) * Ck.ease(p)
            val y = y0 + (fy - y0) * Ck.ease(p) - sin(p * PI.toFloat()) * h * 0.18f
            val a = Ck.window(p, 0f, 1f, 0.12f)
            Hh.tile(c, x, y, sh * (0.24f - 0.1f * p), j + floor(t / (period * 3f)).toInt(), a)
        }
    }
    Hh.folder(c, fx, fy, fs, if (after) Ck.AMBER else Ck.alpha(Ck.MUTED, 0.8f), if (after) 0.5f else 0f)
    Ck.tag(c, count.toString(), fx, fy - fs * 0.75f, 11f * Ck.d, if (after) Ck.AMBER else Ck.MUTED)
}
