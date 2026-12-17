package com.sbro.emucored.ui.common.helppreview

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.Shader
import com.sbro.emucored.ui.common.helppreview.EmuKit.AMBER
import com.sbro.emucored.ui.common.helppreview.EmuKit.BLUE
import com.sbro.emucored.ui.common.helppreview.EmuKit.GREEN
import com.sbro.emucored.ui.common.helppreview.EmuKit.TEAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.alpha
import kotlin.math.ceil
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.roundToInt
import kotlin.math.sin
import kotlin.math.sqrt

// N64 previews: a low-poly 3D scene (faceted hills, a checkered field fading into fog, a cone tree and a
// spinning gem), drawn with real polygons at the chosen render size.

private object N64 {
    val fill = Paint()
    val path = Path()
    private var skyShader: Shader? = null
    private var skyKey = 0f

    const val FOG = 0xFFBFE0F2.toInt()
    private const val SKY_TOP = 0xFF3F7FD6.toInt()

    /** Draws the scene into a [w] x [h] area at the origin; [aa] turns polygon edge smoothing on. */
    fun scene(c: Canvas, w: Float, h: Float, t: Float, aa: Boolean, monitor: Bitmap? = null, monitorOn: Boolean = true, spike: Float = 0f) {
        fill.isAntiAlias = aa
        fill.style = Paint.Style.FILL
        val horizon = h * 0.5f
        if (skyShader == null || skyKey != h) {
            skyKey = h
            skyShader = LinearGradient(0f, 0f, 0f, horizon, SKY_TOP, FOG, Shader.TileMode.CLAMP)
        }
        fill.shader = skyShader
        c.drawRect(0f, 0f, w, horizon + 1f, fill)
        fill.shader = null
        // Faceted mountains: each a lit and a shaded triangle.
        val pan = t * 0.02f
        for (i in 0 until 5) {
            val mx = ((i * 0.27f + 0.1f - pan) % 1.35f + 1.35f) % 1.35f - 0.18f
            val mh = h * (0.17f + 0.07f * ((i * 37) % 5) / 4f)
            val mw = w * (0.2f + 0.04f * (i % 3))
            val px = mx * w
            tri(c, px - mw / 2f, horizon, px, horizon - mh, px + mw * 0.08f, horizon, MiniScene.mix(0xFF7E9EC4.toInt(), FOG, 0.35f))
            tri(c, px, horizon - mh, px + mw / 2f, horizon, px + mw * 0.08f, horizon, MiniScene.mix(0xFF5A7AA6.toInt(), FOG, 0.35f))
        }
        // The checkered field rushing toward the camera, on a fogged base reaching the horizon.
        fill.color = MiniScene.mix(0xFF578F45.toInt(), FOG, 0.8f)
        c.drawRect(0f, horizon, w, h, fill)
        val rows = 14
        val scroll = RetroKit.frac(t * 0.9f)
        for (r in rows - 1 downTo 0) {
            val z0 = 1f + r + scroll
            val z1 = z0 - 1f
            val y0 = horizon + h * 0.5f * (1f / z0) * 1.6f
            val y1 = if (z1 <= 0.2f) h + 1f else horizon + h * 0.5f * (1f / z1) * 1.6f
            for (col in -8..8) {
                val xa0 = w / 2f + (col - 0.5f) * w * 0.32f / z0
                val xb0 = w / 2f + (col + 0.5f) * w * 0.32f / z0
                val zz = max(z1, 0.2f)
                val xa1 = w / 2f + (col - 0.5f) * w * 0.32f / zz
                val xb1 = w / 2f + (col + 0.5f) * w * 0.32f / zz
                val light = ((col + r + floor(t * 0.9f).toInt()) and 1) == 0
                val base = if (light) 0xFF62B04A.toInt() else 0xFF4C9440.toInt()
                val fog = (z0 / rows).coerceIn(0f, 1f)
                quad(c, xa0, y0, xb0, y0, xb1, y1, xa1, y1, MiniScene.mix(base, FOG, fog * 0.85f))
            }
        }
        // A cone tree on the left, its shadow first.
        tree(c, w * 0.2f, h * 0.84f, h * 0.36f, spike)
        tree(c, w * 0.86f, h * 0.64f, h * 0.2f, 0f)
        // An in-world screen that shows a copy of the frame (a framebuffer effect).
        if (monitor != null) monitorPost(c, w, h, monitor, monitorOn, t)
        // The gem, floating and spinning.
        gem(c, w * 0.55f, h * (0.5f + 0.03f * sin(t * 2f)), h * 0.16f, t * 1.4f, h)
    }

    private fun tri(c: Canvas, x0: Float, y0: Float, x1: Float, y1: Float, x2: Float, y2: Float, color: Int) {
        path.reset()
        path.moveTo(x0, y0); path.lineTo(x1, y1); path.lineTo(x2, y2); path.close()
        fill.color = color
        c.drawPath(path, fill)
    }

    private fun quad(c: Canvas, x0: Float, y0: Float, x1: Float, y1: Float, x2: Float, y2: Float, x3: Float, y3: Float, color: Int) {
        path.reset()
        path.moveTo(x0, y0); path.lineTo(x1, y1); path.lineTo(x2, y2); path.lineTo(x3, y3); path.close()
        fill.color = color
        c.drawPath(path, fill)
    }

    private fun tree(c: Canvas, x: Float, base: Float, size: Float, spike: Float) {
        fill.color = 0x40000000
        EmuKit.rect.set(x - size * 0.32f, base - size * 0.05f, x + size * 0.32f, base + size * 0.06f)
        c.drawOval(EmuKit.rect, fill)
        quad(c, x - size * 0.05f, base, x + size * 0.05f, base, x + size * 0.05f, base - size * 0.25f, x - size * 0.05f, base - size * 0.25f, 0xFF7A4E2E.toInt())
        // Two stacked cones, lit on the left.
        for (k in 0..1) {
            val by = base - size * (0.2f + k * 0.3f)
            val top = by - size * 0.5f
            val half = size * (0.3f - k * 0.07f)
            tri(c, x - half, by, x, top, x, by + size * 0.04f, 0xFF3FA05A.toInt())
            tri(c, x, top, x + half, by, x, by + size * 0.04f, 0xFF2A7444.toInt())
        }
        // A broken vertex: one point of the top cone shoots off across the screen.
        if (spike > 0f) {
            val top = base - size * 1f
            tri(c, x - size * 0.05f, top + size * 0.2f, x + size * 3.4f * spike, top - size * 0.5f * spike, x + size * 0.12f, top + size * 0.3f, 0xFF2A7444.toInt())
        }
    }

    private val vx = FloatArray(6)
    private val vy = FloatArray(6)
    private val vz = FloatArray(6)
    private val order = IntArray(8)
    private val depthOf = FloatArray(8)
    private val faces = arrayOf(
        intArrayOf(0, 2, 3), intArrayOf(0, 3, 4), intArrayOf(0, 4, 5), intArrayOf(0, 5, 2),
        intArrayOf(1, 3, 2), intArrayOf(1, 4, 3), intArrayOf(1, 5, 4), intArrayOf(1, 2, 5)
    )

    /** A spinning octahedron gem, flat shaded per face, with its shadow on the field. */
    private fun gem(c: Canvas, cx: Float, cy: Float, s: Float, a: Float, h: Float) {
        fill.color = 0x38000000
        EmuKit.rect.set(cx - s * 0.6f, h * 0.8f - s * 0.12f, cx + s * 0.6f, h * 0.8f + s * 0.12f)
        c.drawOval(EmuKit.rect, fill)
        vx[0] = 0f; vy[0] = 1.25f; vz[0] = 0f
        vx[1] = 0f; vy[1] = -1.25f; vz[1] = 0f
        for (k in 0 until 4) {
            val ang = a + k * (Math.PI.toFloat() / 2f)
            vx[2 + k] = cos(ang); vy[2 + k] = 0f; vz[2 + k] = sin(ang)
        }
        for (i in faces.indices) {
            val f = faces[i]
            depthOf[i] = (vz[f[0]] + vz[f[1]] + vz[f[2]]) / 3f
            order[i] = i
        }
        val sorted = order.sortedByDescending { depthOf[it] }
        for (i in sorted) {
            val f = faces[i]
            // Face normal for flat lighting.
            val ax = vx[f[1]] - vx[f[0]]; val ay = vy[f[1]] - vy[f[0]]; val az = vz[f[1]] - vz[f[0]]
            val bx = vx[f[2]] - vx[f[0]]; val by = vy[f[2]] - vy[f[0]]; val bz = vz[f[2]] - vz[f[0]]
            var nx = ay * bz - az * by
            var ny = az * bx - ax * bz
            var nz = ax * by - ay * bx
            val len = sqrt(nx * nx + ny * ny + nz * nz).coerceAtLeast(1e-4f)
            nx /= len; ny /= len; nz /= len
            val lit = (0.35f + 0.65f * (-0.45f * nx + 0.6f * ny - 0.66f * nz).coerceIn(0f, 1f))
            val color = MiniScene.mix(0xFF0E5A66.toInt(), 0xFF8FF2E4.toInt(), lit)
            tri(
                c,
                cx + vx[f[0]] * s, cy - vy[f[0]] * s + vz[f[0]] * s * 0.12f,
                cx + vx[f[1]] * s, cy - vy[f[1]] * s + vz[f[1]] * s * 0.12f,
                cx + vx[f[2]] * s, cy - vy[f[2]] * s + vz[f[2]] * s * 0.12f,
                color
            )
        }
    }

    /** A screen on a post in the field: shows the copied frame, or nothing when the copy is not emulated. */
    private fun monitorPost(c: Canvas, w: Float, h: Float, monitor: Bitmap, on: Boolean, t: Float) {
        val l = w * 0.66f
        val r = w * 0.95f
        val top = h * 0.1f
        val b = top + (r - l) * 0.62f
        quad(c, (l + r) / 2f - w * 0.008f, b, (l + r) / 2f + w * 0.008f, b, (l + r) / 2f + w * 0.008f, h * 0.7f, (l + r) / 2f - w * 0.008f, h * 0.7f, 0xFF5A5F6E.toInt())
        quad(c, l - w * 0.012f, top - w * 0.012f, r + w * 0.012f, top - w * 0.012f, r + w * 0.012f, b + w * 0.012f, l - w * 0.012f, b + w * 0.012f, 0xFF3A3F4A.toInt())
        EmuKit.rect.set(l, top, r, b)
        if (on) {
            RetroKit.src.set(0, 0, monitor.width, monitor.height)
            c.drawBitmap(monitor, RetroKit.src, EmuKit.rect, RetroKit.smooth)
            fill.color = 0x1A9ED8F6
            c.drawRect(EmuKit.rect, fill)
        } else {
            fill.color = 0xFF07090C.toInt()
            c.drawRect(EmuKit.rect, fill)
            // A faint flicker of garbage lines where the copy should be.
            val k = floor(t * 9f).toInt()
            for (i in 0 until 4) {
                val y = top + (b - top) * RetroKit.hash2(i, k)
                fill.color = 0x30FFFFFF
                c.drawRect(l, y, r, y + max(1f, h * 0.006f), fill)
            }
        }
    }
}

private val bitmaps = HashMap<String, Bitmap>()

/** The scene rendered offscreen at [factor] of the panel, edges unsmoothed like a console render. */
private fun n64Shot(key: String, w: Float, h: Float, factor: Float, t: Float, aa: Boolean, spike: Float = 0f): Bitmap {
    val bw = max(8, ceil(w * factor).toInt())
    val bh = max(8, ceil(h * factor).toInt())
    val b = bitmaps[key]?.takeIf { it.width == bw && it.height == bh }
        ?: Bitmap.createBitmap(bw, bh, Bitmap.Config.ARGB_8888).also { bitmaps[key] = it }
    val bc = Canvas(b)
    bc.drawColor(0xFF000000.toInt())
    N64.scene(bc, bw.toFloat(), bh.toFloat(), t, aa, spike = spike)
    return b
}

private fun blit(c: Canvas, b: Bitmap, w: Float, h: Float) {
    RetroKit.src.set(0, 0, b.width, b.height)
    RetroKit.dst.set(0f, 0f, w, h)
    c.drawBitmap(b, RetroKit.src, RetroKit.dst, RetroKit.smooth)
}

/** N64 resolution: native output is soft and stair-stepped when blown up; 4x renders every edge cleanly. */
internal val retroN64Resolution = PreviewDrawer { c, w, h, t, after, _, _ ->
    if (after) N64.scene(c, w, h, t, aa = true) else blit(c, n64Shot("n64n", w, h, 0.25f, t, aa = false), w, h)
}

/**
 * Framebuffer emulation: the in-world screen shows a live copy of the picture when on; off, it stays black
 * with stray lines.
 */
internal val retroN64Framebuffer = PreviewDrawer { c, w, h, t, after, _, _ ->
    val copy = n64Shot("n64fb", w, h, 0.3f, t - 0.05f, aa = true)
    N64.scene(c, w, h, t, aa = true, monitor = copy, monitorOn = after)
}

/**
 * RSP: the picture on top, the RSP below. HLE swaps the microcode for one quick routine (low load, but here
 * a vertex goes wrong now and then); ParaLLEl RSP runs every microcode instruction (higher load, clean).
 */
internal val retroN64Rsp = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val glitch = if (!after) {
        val p = RetroKit.frac(t / 2.4f)
        if (p in 0.45f..0.75f) 1f else 0f
    } else 0f
    // The game picture.
    val pw = w * 0.62f
    val ph = pw * 9f / 16f
    val pl = u * 4f
    val pt = (h - ph) / 2f - u * 2f
    val shot = n64Shot(if (after) "rspB" else "rspA", pw, ph, 0.5f, t, aa = true, spike = glitch)
    RetroKit.src.set(0, 0, shot.width, shot.height)
    EmuKit.rect.set(pl, pt, pl + pw, pt + ph)
    c.drawBitmap(shot, RetroKit.src, EmuKit.rect, RetroKit.smooth)
    EmuKit.stroke.color = 0x40FFFFFF
    EmuKit.stroke.strokeWidth = u * 0.5f
    c.drawRect(EmuKit.rect, EmuKit.stroke)
    // The RSP column on the right: chip, instruction stream, load gauge.
    val cx = pl + pw + (w - pl - pw) / 2f
    val color = if (after) BLUE else TEAL
    EmuKit.chip(c, cx, u * 18f, u * 13f, color, "RSP", u)
    val laneTop = u * 32f
    val laneBottom = u * 66f
    val lw = u * 16f
    EmuKit.card(c, cx - lw / 2f, laneTop, cx + lw / 2f, laneBottom, u)
    c.save()
    c.clipRect(cx - lw / 2f, laneTop + u, cx + lw / 2f, laneBottom - u)
    if (after) {
        // Every instruction, one small bar after another.
        val step = u * 2.6f
        val off = RetroKit.frac(t * 2.2f) * step
        var y = laneTop - step + off
        var i = 0
        while (y < laneBottom) {
            val bw = lw * (0.35f + 0.45f * RetroKit.hash2(i + floor(t * 2.2f).toInt(), 7))
            EmuKit.fill.color = alpha(BLUE, 0.85f)
            EmuKit.rect.set(cx - lw / 2f + u * 2f, y, cx - lw / 2f + u * 2f + bw, y + step * 0.55f)
            c.drawRoundRect(EmuKit.rect, u * 0.5f, u * 0.5f, EmuKit.fill)
            y += step
            i--
        }
    } else {
        // One high-level block standing in for the whole microcode.
        val p = RetroKit.frac(t * 0.8f)
        val y = laneTop + (laneBottom - laneTop) * p - u * 4f
        EmuKit.block(c, cx - lw / 2f + u * 2f, y, cx + lw / 2f - u * 2f, y + u * 9f, TEAL, u)
    }
    c.restore()
    EmuKit.label(c, if (after) "LLE" else "HLE", cx, laneBottom + u * 6f, u * 7.5f, color)
    val load = (if (after) 0.78f else 0.3f) + 0.03f * sin(t * 5f)
    RetroKit.load(c, cx, u * 88f, u, load, !after)
    if (glitch > 0f) EmuKit.badge(c, pl + pw * 0.2f, pt + u * 8f, u * 4f, false, u)
}
