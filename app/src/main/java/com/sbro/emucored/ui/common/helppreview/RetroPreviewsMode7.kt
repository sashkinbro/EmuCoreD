// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Canvas
import com.sbro.emucored.ui.common.helppreview.EmuKit.AMBER
import com.sbro.emucored.ui.common.helppreview.EmuKit.GREEN
import com.sbro.emucored.ui.common.helppreview.EmuKit.INK
import com.sbro.emucored.ui.common.helppreview.EmuKit.TEAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.alpha
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.roundToInt
import kotlin.math.sin
import kotlin.math.sqrt

// SNES Mode 7: a flat, rotating and scaling background plane seen in perspective, the classic racing floor.
// The fast PPU can render it above the console resolution ("HD Mode 7"); these previews show the options.

/** The 128x128 ground map: a circular race track with kerbs on a checkered field around a pond. */
private val TRACK: IntArray by lazy {
    val n = 128
    val out = IntArray(n * n)
    val grassA = 0xFF6FA84E.toInt()
    val grassB = 0xFF5E9643.toInt()
    val gridLine = 0xFF467A36.toInt()
    val road = 0xFFB89A72.toInt()
    val roadDark = 0xFFA68862.toInt()
    val kerbRed = 0xFFE8963A.toInt()
    val kerbWhite = 0xFFF4ECDC.toInt()
    val water = 0xFF2F7FC8.toInt()
    val waterLight = 0xFF5FA8E8.toInt()
    val sand = 0xFFE8C88A.toInt()
    for (y in 0 until n) for (x in 0 until n) {
        val dx = x + 0.5f - 64f
        val dy = y + 0.5f - 64f
        val r = sqrt(dx * dx + dy * dy)
        val d = r - 40f
        val ang = kotlin.math.atan2(dy, dx)
        val along = ((ang + Math.PI.toFloat()) / (2f * Math.PI.toFloat()) * 64f).toInt()
        out[y * n + x] = when {
            kotlin.math.abs(d) < 6.5f -> {
                // Start line: a checkered band across the track at the top.
                if (kotlin.math.abs(dx) < 2.5f && dy < 0f) {
                    if (((x + y) and 1) == 0) kerbWhite else 0xFF2A3346.toInt()
                } else if (kotlin.math.abs(d) < 0.6f && (along and 1) == 0) kerbWhite
                else if (((x shr 2) + (y shr 2)) and 1 == 0) road else roadDark
            }
            kotlin.math.abs(d) < 8.5f -> if ((along and 1) == 0) kerbRed else kerbWhite
            r < 20f -> if ((((x + y) shr 1) and 7) == 0) waterLight else water
            r < 23f -> sand
            // Field tiles with thin furrows: fine detail that shimmers in the distance.
            (x and 15) == 0 || (y and 15) == 0 -> gridLine
            else -> {
                val base = if ((((x shr 4) + (y shr 4)) and 1) == 0) grassA else grassB
                if ((x and 1) == 0) MiniScene.mix(base, gridLine, 0.35f) else base
            }
        }
    }
    out
}

private const val BASE_W = 160
private const val BASE_H = 90
private const val HORIZON = 30f
private const val CAM_H = 9f
private const val FOCAL = 120f

private val SKY_TOP = 0xFF2B5E9E.toInt()
private val SKY_LOW = 0xFFF4C58A.toInt()
private val HILL_FAR = 0xFF6F8FB8.toInt()
private val HILL_NEAR = 0xFF3F6E8A.toInt()

/** Mode 7 render settings. */
private class M7(
    val scale: Int,
    /** Correct depth per output line (true) or interpolated across groups of console lines (false). */
    val perspective: Boolean = true,
    /** Samples per pixel along each axis. */
    val samples: Int = 1,
    /** Mosaic block size in console pixels, or 1 for none. */
    val mosaic: Int = 1,
    /** Whether the mosaic blocks are console pixels (true) or output pixels (false). */
    val mosaicAtBase: Boolean = true
)

private val racerPal = IntArray(16).also {
    it[1] = 0xFF1B1A26.toInt(); it[3] = 0xFF2F8FD8.toInt(); it[4] = 0xFFF4F0E6.toInt()
    it[5] = 0xFF9ED8F6.toInt(); it[6] = 0xFFFFD24A.toInt(); it[10] = 0xFFE0563A.toInt()
}

/**
 * Renders the Mode 7 scene at [o].scale times the console resolution into a frame: banded sky, distant
 * hills that turn with the camera, and the track plane; the racer sprite stays at console pixel size.
 */
private fun mode7(key: String, t: Float, o: M7): PixelFrame {
    val s = o.scale
    val f = RetroKit.frame(key, BASE_W * s, BASE_H * s)
    val w = f.w
    val tex = TRACK
    // The camera drives round the track.
    val a = t * 0.32f
    val cx = 64f + cos(a) * 40f
    val cy = 64f + sin(a) * 40f
    val fx = -sin(a)
    val fy = cos(a)
    val rx = -fy
    val ry = fx
    val heading = a
    val horizon = HORIZON * s
    // Sky and hills, computed in console pixels so they stay blocky.
    for (y in 0 until horizon.toInt()) {
        val by = y / s
        f.rect(0, y, w, 1, RetroKit.mix(SKY_TOP, SKY_LOW, floor(by / 3f) * 3f / HORIZON))
    }
    for (x in 0 until w) {
        val bx = x / s
        val m = bx + heading * 160f
        val far = (7f + 4f * sin(m * 0.05f) + 2f * sin(m * 0.13f + 2f)).toInt()
        val near = (3f + 3f * sin(m * 0.09f + 1f) + 1.5f * sin(m * 0.23f)).toInt()
        f.rect(x, ((HORIZON - far) * s).toInt(), 1, far * s, HILL_FAR)
        f.rect(x, ((HORIZON - near) * s).toInt(), 1, near * s, HILL_NEAR)
    }
    // The plane.
    val n = o.samples
    val inv = 1f / (n * n)
    for (y in horizon.toInt() until f.h) {
        val row = y * w
        for (x in 0 until w) {
            var rs = 0
            var gs = 0
            var bs = 0
            for (sy in 0 until n) for (sx in 0 until n) {
                val py = (y + (sy + 0.5f) / n) / s
                val pxl = (x + (sx + 0.5f) / n) / s
                val z = depth(py, o.perspective)
                val lat = (pxl - BASE_W / 2f) * z / FOCAL
                val wx = cx + fx * z + rx * lat
                val wy = cy + fy * z + ry * lat
                val p = tex[(floor(wy).toInt() and 127) * 128 + (floor(wx).toInt() and 127)]
                rs += (p shr 16) and 0xFF
                gs += (p shr 8) and 0xFF
                bs += p and 0xFF
            }
            var p = if (n == 1) (0xFF shl 24) or (rs shl 16) or (gs shl 8) or bs
            else (0xFF shl 24) or ((rs * inv).toInt() shl 16) or ((gs * inv).toInt() shl 8) or (bs * inv).toInt()
            // Haze near the horizon.
            val hz = (y / s.toFloat() - HORIZON)
            if (hz < 6f) p = RetroKit.mix(SKY_LOW, p, hz / 6f)
            f.px[row + x] = p
        }
    }
    // Mosaic: each block takes its top-left pixel.
    val m = if (o.mosaicAtBase) o.mosaic * s else o.mosaic
    if (m > 1) {
        val top = horizon.toInt()
        for (y in top until f.h) {
            val by = top + (y - top) / m * m
            for (x in 0 until w) f.px[y * w + x] = f.px[by * w + x / m * m]
        }
    }
    // The racer, at console pixel size.
    val bob = if (RetroKit.frac(t * 3f) < 0.5f) 0 else 1
    val sx0 = (BASE_W - Sprites.RACER.w) / 2
    val sy0 = BASE_H - Sprites.RACER.h - 6 + bob
    for (yy in 0 until Sprites.RACER.h) for (xx in 0 until Sprites.RACER.w) {
        val i = Sprites.RACER.at(xx, yy)
        if (i != 0) f.rect((sx0 + xx) * s, (sy0 + yy) * s, s, s, racerPal[i])
    }
    return f
}

/** Ground distance for a console-space line [py]; without perspective correction it is interpolated linearly. */
private fun depth(py: Float, perspective: Boolean): Float {
    val dy = py - HORIZON
    if (perspective) return CAM_H * FOCAL / dy.coerceAtLeast(0.35f)
    // Exact at every 16th console line, straight lines in between: the plane bends at each group.
    val g = 16f
    val y0 = floor(dy / g) * g
    val z0 = CAM_H * FOCAL / y0.coerceAtLeast(0.35f)
    val z1 = CAM_H * FOCAL / (y0 + g)
    return z0 + (z1 - z0) * ((dy - y0) / g)
}

private fun drawFrame(c: Canvas, f: PixelFrame, w: Float, h: Float) = RetroKit.fill(c, f, w, h, RetroKit.nearest)

/** HD Mode 7 scale: the plane at console resolution (blocky, stair-stepped kerbs) or rendered at 4x. */
internal val retroMode7Scale = PreviewDrawer { c, w, h, t, after, _, _ ->
    drawFrame(c, mode7(if (after) "m7s4" else "m7s1", t, M7(if (after) 4 else 1)), w, h)
}

/** Perspective correction: off, the HD plane bends into kinks between groups of lines; on, kerbs run straight. */
internal val retroMode7Perspective = PreviewDrawer { c, w, h, t, after, _, _ ->
    drawFrame(c, mode7(if (after) "m7pB" else "m7pA", t, M7(3, perspective = after)), w, h)
}

/** Supersampling: off, the far checkers break into shimmering noise; on, they settle into smooth tone. */
internal val retroMode7Supersample = PreviewDrawer { c, w, h, t, after, _, _ ->
    drawFrame(c, mode7(if (after) "m7ssB" else "m7ssA", t, M7(2, samples = if (after) 3 else 1)), w, h)
}

/**
 * Mosaic: the game pixelates the plane for a transition. On, the blocks are console-sized as intended; off,
 * the mosaic works on HD pixels and the effect almost vanishes.
 */
internal val retroMode7Mosaic = PreviewDrawer { c, w, h, t, after, _, _ ->
    val p = RetroKit.frac(t / 3.2f)
    val k = if (p < 0.25f) 0f else sin((p - 0.25f) / 0.75f * Math.PI.toFloat())
    val m = 1 + (k * 7f).roundToInt()
    drawFrame(c, mode7(if (after) "m7mB" else "m7mA", t, M7(3, mosaic = m, mosaicAtBase = after)), w, h)
}

/**
 * Fast PPU: off, the accurate PPU draws the plane at console resolution and works the CPU hard; on, the fast
 * PPU needs far less work and unlocks HD Mode 7. A card shows the load.
 */
internal val retroPpuFast = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    drawFrame(c, mode7(if (after) "m7f3" else "m7f1", t, M7(if (after) 3 else 1)), w, h)
    val load = (if (after) 0.38f else 0.84f) + 0.03f * sin(t * 4f)
    val cx = w / 2f
    val cy = u * 14f
    EmuKit.card(c, cx - u * 25f, cy - u * 10f, cx + u * 25f, cy + u * 10f, u)
    EmuKit.chip(c, cx - u * 14f, cy, u * 11f, if (after) TEAL else AMBER, "PPU", u)
    EmuKit.gauge(c, cx + u * 3f, cy + u * 4f, u * 8f, load, if (after) GREEN else AMBER, u)
    EmuKit.label(c, EmuKit.num((load * 100f).roundToInt()), cx + u * 18f, cy - u * 1.5f, u * 7f, if (after) GREEN else AMBER)
    EmuKit.label(c, "%", cx + u * 18f, cy + u * 5f, u * 4.5f, alpha(INK, 0.7f))
    EmuKit.readout(c, u * 14f, h - u * 10f, if (after) "HD" else "1x", null, if (after) TEAL else alpha(INK, 0.8f), u, 6.5f)
}
