// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.BitmapShader
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RadialGradient
import android.graphics.Shader
import com.sbro.emucored.ui.common.helppreview.EmuKit.AMBER
import com.sbro.emucored.ui.common.helppreview.EmuKit.CORAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.TEAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.alpha
import com.sbro.emucored.ui.common.helppreview.EmuKit.fill
import com.sbro.emucored.ui.common.helppreview.EmuKit.stroke
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.sin
import kotlin.math.sqrt

// Close-ups of surfaces: torch light on a dungeon floor and wall (per-pixel lighting), a banner and a shadow
// fighting with the wall behind them (fast depth), a replacement texture pack, and a paper cut-out whose
// on-screen bounds the game asks the GPU for (bounding box).

/* ---------------------------------------------------------------- per-pixel lighting */

private object Dungeon {
    const val SPAN = 8f
    const val Z_NEAR = 0.9f
    const val Z_WALL = 5f
    const val WALL_H = 5f
    const val CAM_H = 1.6f

    val p = Paint(Paint.ANTI_ALIAS_FLAG)
    val mesh = Paint().apply { xfermode = GfxKit.multiplyMode }
    val path = Path()
    var verts = FloatArray(0)
    var colors = IntArray(0)
    var indices = ShortArray(0)
    val tmp = FloatArray(3)

    // Projection for the current frame.
    var cx = 0f
    var hz = 0f
    var f = 0f

    fun sx(x: Float, z: Float) = cx + x * f / z
    fun sy(y: Float, z: Float) = hz + (CAM_H - y) * f / z

    /** The lantern, drifting around the middle of the room. */
    var lx = 0f
    var ly = 0f
    var lz = 0f

    fun light(t: Float) {
        lx = 1.5f * sin(t * 0.6f)
        ly = 0.75f + 0.1f * sin(t * 2.3f)
        lz = 2.6f + 0.9f * sin(t * 0.37f + 0.6f)
    }

    /** Lighting at a point with normal (nx, ny, nz): ambient plus a warm point light, as a colour. */
    fun shade(x: Float, y: Float, z: Float, nx: Float, ny: Float, nz: Float): Int {
        val dx = lx - x
        val dy = ly - y
        val dz = lz - z
        val dist2 = dx * dx + dy * dy + dz * dz
        val dist = sqrt(dist2)
        val lambert = max(0f, (dx * nx + dy * ny + dz * nz) / dist)
        val k = lambert * 4.2f / (1f + dist2 * 0.85f)
        val r = (0.2f + k * 1.0f).coerceAtMost(1f)
        val g = (0.21f + k * 0.8f).coerceAtMost(1f)
        val b = (0.27f + k * 0.52f).coerceAtMost(1f)
        return (0xFF shl 24) or ((r * 255).toInt() shl 16) or ((g * 255).toInt() shl 8) or (b * 255).toInt()
    }

    fun ensure(nx: Int, ny: Int) {
        val n = (nx + 1) * (ny + 1)
        if (verts.size < n * 2) {
            verts = FloatArray(n * 2)
            colors = IntArray(n)
        }
        if (indices.size < nx * ny * 6) indices = ShortArray(nx * ny * 6)
    }

    /**
     * The light over a surface as nx × ny polygons, lit at their corners and blended in between (as the console
     * does per vertex); with many small polygons this is the same as lighting every pixel.
     */
    fun lightMesh(c: Canvas, nx: Int, ny: Int, wall: Boolean) {
        ensure(nx, ny)
        var v = 0
        for (j in 0..ny) for (i in 0..nx) {
            val x = -SPAN + 2f * SPAN * i / nx
            if (wall) {
                tmp[0] = x; tmp[1] = WALL_H * j / ny; tmp[2] = Z_WALL
            } else {
                tmp[0] = x; tmp[1] = 0f; tmp[2] = Z_NEAR * 0.7f + (Z_WALL - Z_NEAR * 0.7f) * j / ny
            }
            verts[v * 2] = sx(tmp[0], tmp[2])
            verts[v * 2 + 1] = sy(tmp[1], tmp[2])
            colors[v] = if (wall) shade(tmp[0], tmp[1], tmp[2], 0f, 0f, -1f) else shade(tmp[0], tmp[1], tmp[2], 0f, 1f, 0f)
            v++
        }
        var k = 0
        for (j in 0 until ny) for (i in 0 until nx) {
            val a = (j * (nx + 1) + i).toShort()
            val b = (a + 1).toShort()
            val cc = (a + nx + 1).toShort()
            val d = (cc + 1).toShort()
            indices[k++] = a; indices[k++] = b; indices[k++] = cc
            indices[k++] = b; indices[k++] = d; indices[k++] = cc
        }
        c.drawVertices(Canvas.VertexMode.TRIANGLES, v * 2, verts, 0, null, 0, colors, 0, indices, 0, k, mesh)
    }
}

/**
 * Per-pixel lighting: a lantern drifts through a stone room. Off lights only the corners of the room's few big
 * polygons and blends between them, so the light is a smeared diamond that dims whenever the lantern sits
 * between corners; On lights every pixel and the lantern casts a round, even pool on the floor and wall.
 */
internal val dgPerPixelLighting = PreviewDrawer { c, w, h, t, after, _, _ ->
    val D = Dungeon
    D.cx = w / 2f
    D.hz = h * 0.36f
    D.f = h * 0.62f
    D.light(t)
    val p = D.p
    p.style = Paint.Style.FILL
    val zw = D.Z_WALL
    // Back wall of bricks, covering the whole top.
    p.color = 0xFF4A443B.toInt()
    c.drawRect(0f, 0f, w, D.sy(0f, zw) + 1f, p)
    val rows = 10
    for (j in 0 until rows) {
        val y0 = D.WALL_H * j / rows
        val y1 = D.WALL_H * (j + 1) / rows
        val shift = if (j % 2 == 0) 0f else 0.5f
        var x = -D.SPAN - shift
        var n = 0
        while (x < D.SPAN) {
            val x1 = x + 1f
            p.color = EmuKit.mix(0xFFB3A994.toInt(), 0xFF968E7E.toInt(), GfxKit.hash(j * 31 + n))
            c.drawRect(D.sx(x, zw) + 0.8f, D.sy(y1, zw) + 0.8f, D.sx(x1, zw) - 0.8f, D.sy(y0, zw) - 0.8f, p)
            x = x1
            n++
        }
    }
    // Floor slabs with dark joints.
    val slabsX = 10
    val slabsZ = 5
    p.color = 0xFF3B352D.toInt()
    c.drawRect(0f, D.sy(0f, zw), w, h, p)
    for (j in 0 until slabsZ) for (i in 0 until slabsX) {
        val x0 = -D.SPAN + i * (D.SPAN * 2f / slabsX)
        val x1 = x0 + D.SPAN * 2f / slabsX
        val z0 = D.Z_NEAR * 0.7f + j * ((zw - D.Z_NEAR * 0.7f) / slabsZ)
        val z1 = z0 + (zw - D.Z_NEAR * 0.7f) / slabsZ
        val inset = 0.05f
        p.color = EmuKit.mix(0xFFC2B79F.toInt(), 0xFFA69B85.toInt(), GfxKit.hash(i * 13 + j * 7))
        D.path.reset()
        D.path.moveTo(D.sx(x0 + inset, z0 + inset), D.sy(0f, z0 + inset))
        D.path.lineTo(D.sx(x1 - inset, z0 + inset), D.sy(0f, z0 + inset))
        D.path.lineTo(D.sx(x1 - inset, z1 - inset), D.sy(0f, z1 - inset))
        D.path.lineTo(D.sx(x0 + inset, z1 - inset), D.sy(0f, z1 - inset))
        D.path.close()
        c.drawPath(D.path, p)
    }
    // Lighting: five big polygons across (Off) or a fine mesh (On).
    if (after) {
        D.lightMesh(c, 48, 32, wall = false)
        D.lightMesh(c, 48, 24, wall = true)
    } else {
        D.lightMesh(c, 5, 3, wall = false)
        D.lightMesh(c, 5, 2, wall = true)
    }
    // The lantern: a flame in a glow.
    val tx = D.sx(D.lx, D.lz)
    val ty = D.sy(D.ly, D.lz)
    val s = D.f / D.lz
    val flicker = 0.85f + 0.15f * sin(t * 17f) * sin(t * 5.3f)
    EmuKit.glow(c, tx, ty, s * 0.1f * flicker, 0xFFFFC56B.toInt(), 1f)
    fill.color = 0xFFFFF3D6.toInt()
    c.drawCircle(tx, ty, s * 0.055f, fill)
}

/* ---------------------------------------------------------------- fast depth */

private var wallShader: BitmapShader? = null
private val wallMatrix = Matrix()
private val banner = Path()
private val stripe = Path()

/** Lays the wall texture over (l, t, r, b), as a shader for [GfxKit.fx]. */
private fun wallPaint(l: Float, t: Float, r: Float, b: Float): Paint {
    val tex = DgTextures.hi
    val sh = wallShader ?: BitmapShader(tex, Shader.TileMode.REPEAT, Shader.TileMode.REPEAT).also { wallShader = it }
    wallMatrix.reset()
    val scale = (b - t) / tex.height * 0.55f
    wallMatrix.setScale(scale, scale)
    wallMatrix.postTranslate(l, t)
    sh.setLocalMatrix(wallMatrix)
    val p = GfxKit.fx
    p.shader = sh
    p.isFilterBitmap = true
    return p
}

/**
 * Fast depth: a banner hangs flat on a wall and a barrel throws a shadow on the floor. Precise depth (Off)
 * keeps them on top; the faster approximation (On) can't tell them from the surface behind, and stripes of
 * wall and floor flicker through.
 */
internal val dgFastDepth = PreviewDrawer { c, w, h, t, after, _, d ->
    val floorY = h * 0.7f
    val sway = sin(t * 0.35f) * w * 0.015f
    c.save()
    c.translate(sway, 0f)
    // Wall.
    c.drawRect(-w * 0.1f, 0f, w * 1.1f, floorY, wallPaint(-w * 0.1f, 0f, w * 1.1f, floorY))
    GfxKit.fxDone()
    // Floor: sand-coloured slabs in perspective.
    fill.color = 0xFF8C7A5C.toInt()
    c.drawRect(-w * 0.1f, floorY, w * 1.1f, h, fill)
    stroke.color = 0x40000000
    stroke.strokeWidth = 1.2f * d
    for (i in -6..6) {
        val x0 = w / 2f + i * w * 0.12f
        c.drawLine(x0, floorY, w / 2f + i * w * 0.3f, h, stroke)
    }
    for (k in 1..3) {
        val y = floorY + (h - floorY) * (k * k) / 10f
        c.drawLine(-w * 0.1f, y, w * 1.1f, y, stroke)
    }
    // Wall shading towards the corner.
    fill.shader = LinearGradient(0f, floorY - h * 0.2f, 0f, floorY, 0x00000000, 0x66000000, Shader.TileMode.CLAMP)
    c.drawRect(-w * 0.1f, floorY - h * 0.2f, w * 1.1f, floorY, fill)
    fill.shader = null

    // The banner: a pennant with two stripes and an emblem, hanging from a rod.
    val bl = w * 0.33f
    val br = w * 0.67f
    val bt = h * 0.1f
    val bb = h * 0.56f
    stroke.color = 0xFF5A4030.toInt()
    stroke.strokeWidth = 3f * d
    c.drawLine(bl - w * 0.03f, bt, br + w * 0.03f, bt, stroke)
    banner.reset()
    banner.moveTo(bl, bt)
    banner.lineTo(br, bt)
    banner.lineTo(br, bb - h * 0.08f)
    banner.lineTo((bl + br) / 2f, bb)
    banner.lineTo(bl, bb - h * 0.08f)
    banner.close()
    fill.color = 0xFF2A5D8F.toInt()
    c.drawPath(banner, fill)
    c.save()
    c.clipPath(banner)
    fill.color = 0xFFE7C35A.toInt()
    c.drawRect(bl, bt + (bb - bt) * 0.18f, br, bt + (bb - bt) * 0.26f, fill)
    c.drawRect(bl, bt + (bb - bt) * 0.7f, br, bt + (bb - bt) * 0.76f, fill)
    // Emblem: a star.
    val ex = (bl + br) / 2f
    val ey = bt + (bb - bt) * 0.47f
    val er = (bb - bt) * 0.14f
    GfxKit.path.reset()
    for (i in 0 until 10) {
        val a = -Math.PI.toFloat() / 2f + i * Math.PI.toFloat() / 5f
        val rr = if (i % 2 == 0) er else er * 0.45f
        if (i == 0) GfxKit.path.moveTo(ex + cos(a) * rr, ey + sin(a) * rr) else GfxKit.path.lineTo(ex + cos(a) * rr, ey + sin(a) * rr)
    }
    GfxKit.path.close()
    c.drawPath(GfxKit.path, fill)
    c.restore()

    // A barrel and its shadow on the floor.
    val bx = w * 0.5f
    val shadowL = bx - w * 0.2f
    val shadowR = bx + w * 0.24f
    val shadowT = floorY + h * 0.11f
    val shadowB = floorY + h * 0.23f
    fill.color = 0x8C000000.toInt()
    EmuKit.rect.set(shadowL, shadowT, shadowR, shadowB)
    c.drawOval(EmuKit.rect, fill)
    barrel(c, bx, floorY + h * 0.18f, h * 0.27f)

    if (after) {
        // Depth too coarse: the wall and floor win in flickering bands.
        val frame = floor(t * 14f).toInt()
        c.save()
        c.clipPath(banner)
        val p = wallPaint(-w * 0.1f, 0f, w * 1.1f, floorY)
        zStripes(c, bl, bt, br, bb, frame, 0, p)
        GfxKit.fxDone()
        c.restore()
        c.save()
        GfxKit.path.reset()
        EmuKit.rect.set(shadowL, shadowT, shadowR, shadowB)
        GfxKit.path.addOval(EmuKit.rect, Path.Direction.CW)
        c.clipPath(GfxKit.path)
        // The barrel stays in front.
        c.clipOutRect(bx - h * 0.13f, floorY + h * 0.18f - h * 0.27f, bx + h * 0.13f, floorY + h * 0.18f)
        fill.color = 0xFF8C7A5C.toInt()
        zStripes(c, shadowL, shadowT, shadowR, shadowB, frame, 7, fill)
        c.restore()
    }
    c.restore()
}

/** Bands across (l, t, r, b) that come and go frame by frame, filled with [paint]. */
private fun zStripes(c: Canvas, l: Float, t: Float, r: Float, b: Float, frame: Int, seed: Int, paint: Paint) {
    val n = 9
    val h = b - t
    val slant = (r - l) * 0.35f
    for (i in 0 until n) {
        if (GfxKit.hash(seed + i * 17 + frame * 5) < 0.45f) continue
        val y0 = t - slant + (h + slant * 2f) * i / n
        val y1 = y0 + (h + slant * 2f) / n * (0.35f + 0.6f * GfxKit.hash(i * 3 + frame * 11 + seed))
        val wob = (GfxKit.hash(i + frame * 7) - 0.5f) * h * 0.05f
        stripe.reset()
        stripe.moveTo(l, y0 + wob)
        stripe.lineTo(r, y0 + slant)
        stripe.lineTo(r, y1 + slant)
        stripe.lineTo(l, y1 - wob)
        stripe.close()
        c.drawPath(stripe, paint)
    }
}

private fun barrel(c: Canvas, cx: Float, bottom: Float, s: Float) {
    val hw = s * 0.42f
    val top = bottom - s
    fill.shader = LinearGradient(cx - hw, 0f, cx + hw, 0f,
        intArrayOf(0xFF5B3A22.toInt(), 0xFFA06B3C.toInt(), 0xFF6B4428.toInt(), 0xFF3E2817.toInt()),
        floatArrayOf(0f, 0.35f, 0.7f, 1f), Shader.TileMode.CLAMP)
    EmuKit.rect.set(cx - hw, top, cx + hw, bottom)
    c.drawRoundRect(EmuKit.rect, s * 0.16f, s * 0.08f, fill)
    fill.shader = null
    fill.color = 0xFF3A3F47.toInt()
    for (k in floatArrayOf(0.16f, 0.5f, 0.84f)) {
        val y = top + s * k
        c.drawRect(cx - hw, y - s * 0.03f, cx + hw, y + s * 0.03f, fill)
    }
    fill.color = 0xFF7A5232.toInt()
    EmuKit.rect.set(cx - hw * 0.92f, top - s * 0.05f, cx + hw * 0.92f, top + s * 0.07f)
    c.drawOval(EmuKit.rect, fill)
}

/* ---------------------------------------------------------------- high-resolution textures */

private val hiresPaint = Paint(Paint.FILTER_BITMAP_FLAG or Paint.ANTI_ALIAS_FLAG)
private var vignette: Shader? = null
private var vignetteKey = 0L

/**
 * High-resolution textures: the same stone wall with the game's own small texture (Off: smeared bricks)
 * and with a replacement pack (On: crisp bevels, cracks and moss).
 */
internal val dgHiresTextures = PreviewDrawer { c, w, h, t, after, _, _ ->
    val tex = if (after) DgTextures.hi else DgTextures.lo
    val zoom = 1.25f + 0.08f * sin(t * 0.4f)
    val dw = w * zoom
    val dh = dw * 160f / 256f
    val ox = (w - dw) / 2f + sin(t * 0.27f) * w * 0.05f
    val oy = (h - dh) / 2f + sin(t * 0.33f) * h * 0.04f
    Dg.bitmap(c, tex, ox, oy, ox + dw, oy + dh, hiresPaint)
    val key = (w.toLong() shl 32) or h.toLong()
    if (vignette == null || key != vignetteKey) {
        vignetteKey = key
        vignette = RadialGradient(w * 0.5f, h * 0.45f, max(w, h) * 0.7f,
            intArrayOf(0x00000000, 0x00000000, 0x8C000000.toInt()), floatArrayOf(0f, 0.55f, 1f), Shader.TileMode.CLAMP)
    }
    fill.shader = vignette
    fill.color = 0xFF000000.toInt()
    c.drawRect(0f, 0f, w, h, fill)
    fill.shader = null
}

/* ---------------------------------------------------------------- bounding box */

private val paper = Path()

/**
 * Disable bounding box: a paper cut-out spins on a paper stage, and the game asks the GPU for its on-screen
 * bounds (the dashed box) to draw it. Emulated (Off), the box follows the figure; disabled (On), the box never
 * updates and the figure is cut off by a stale, too-small box, at less GPU work.
 */
internal val dgDisableBbox = PreviewDrawer { c, w, h, t, after, _, d ->
    val u = Dg.u(h)
    // Paper stage.
    fill.shader = LinearGradient(0f, 0f, 0f, h, 0xFFF3E7CC.toInt(), 0xFFE0CBA0.toInt(), Shader.TileMode.CLAMP)
    fill.color = 0xFF000000.toInt()
    c.drawRect(0f, 0f, w, h, fill)
    fill.shader = null
    fill.color = 0xFFF2B84B.toInt()
    c.drawCircle(w * 0.82f, h * 0.2f, h * 0.09f, fill)
    paperHill(c, w, h, 0.62f, 0.16f, 0xFF8FBF6A.toInt(), 1.4f, d)
    paperHill(c, w, h, 0.74f, 0.1f, 0xFF6FA552.toInt(), 3.1f, d)
    fill.color = 0xFFB98C58.toInt()
    c.drawRect(0f, h * 0.86f, w, h, fill)
    stroke.color = 0x40000000
    stroke.strokeWidth = u * 0.6f
    c.drawLine(0f, h * 0.86f, w, h * 0.86f, stroke)

    // The figure spins: its width is cos of the turn.
    val cx = w * 0.5f
    val feet = h * 0.86f
    val fh = h * 0.56f
    val turn = t * 1.3f
    val sx = cos(turn)
    val figW = fh * 0.5f * max(abs(sx), 0.04f)
    // Bounds of the figure on screen, with a margin.
    val boxL = cx - figW - u * 2f
    val boxR = cx + figW + u * 2f
    val boxT = feet - fh - u * 2f
    val boxB = feet + u * 1f
    // Disabled: the box was read once, mid-turn, and never again.
    val staleHalf = fh * 0.5f * 0.3f + u * 2f
    c.save()
    if (after) c.clipRect(cx - staleHalf, boxT, cx + staleHalf, boxB)
    figure(c, cx, feet, fh, sx, d)
    c.restore()
    val dashT = t * 1.5f
    if (after) {
        Dg.dashedRect(c, cx - staleHalf, boxT, cx + staleHalf, boxB, CORAL, u * 0.9f, u * 2.4f, dashT)
    } else {
        Dg.dashedRect(c, boxL, boxT, boxR, boxB, TEAL, u * 0.9f, u * 2.4f, dashT)
    }
    // GPU load.
    val ml = w * 0.05f
    Dg.rr(c, ml - u * 2f, h * 0.05f, ml + w * 0.36f, h * 0.17f, u * 2.5f, 0xCC0B121B.toInt())
    Dg.meter(c, ml + u * 1f, h * 0.11f, ml + w * 0.34f, u, "GPU", if (after) 0.46f else 0.63f, if (after) TEAL else AMBER)
    EmuKit.label(c, "BBOX", (boxL + boxR) / 2f, boxT - u * 5f, u * 7f, if (after) CORAL else TEAL)
}

private fun paperHill(c: Canvas, w: Float, h: Float, base: Float, amp: Float, color: Int, phase: Float, d: Float) {
    paper.reset()
    paper.moveTo(0f, h)
    val steps = 24
    for (i in 0..steps) {
        val x = w * i / steps
        val y = h * (base - amp * (0.5f + 0.5f * sin(i * 0.5f + phase)))
        paper.lineTo(x, y)
    }
    paper.lineTo(w, h)
    paper.close()
    c.save()
    c.translate(1.5f * d, 2f * d)
    fill.color = 0x33000000
    c.drawPath(paper, fill)
    c.restore()
    fill.color = color
    c.drawPath(paper, fill)
    stroke.color = 0xFFFFFBF0.toInt()
    stroke.strokeWidth = 1.6f * d
    c.drawPath(paper, stroke)
}

/** A paper cut-out explorer, squeezed sideways by [sx] (negative shows its plain back). */
private fun figure(c: Canvas, cx: Float, feet: Float, fh: Float, sx: Float, d: Float) {
    c.save()
    c.scale(if (abs(sx) < 0.04f) 0.04f * (if (sx < 0) -1f else 1f) else sx, 1f, cx, 0f)
    val back = sx < 0f
    val s = fh
    // White paper border, drawn first and slightly larger.
    for (pass in 0..1) {
        val grow = if (pass == 0) s * 0.025f else 0f
        val body = if (pass == 0) 0xFFFFFDF6.toInt() else if (back) 0xFFD9D2C4.toInt() else 0xFF2E8C8A.toInt()
        val head = if (pass == 0) 0xFFFFFDF6.toInt() else if (back) 0xFFD9D2C4.toInt() else 0xFFF1C9A0.toInt()
        fill.color = body
        EmuKit.rect.set(cx - s * 0.2f - grow, feet - s * 0.62f - grow, cx + s * 0.2f + grow, feet - s * 0.16f + grow)
        c.drawRoundRect(EmuKit.rect, s * 0.08f, s * 0.08f, fill)
        EmuKit.rect.set(cx - s * 0.15f - grow, feet - s * 0.2f, cx + s * 0.15f + grow, feet + grow * 0.5f)
        c.drawRect(EmuKit.rect, fill)
        fill.color = head
        c.drawCircle(cx, feet - s * 0.78f, s * 0.17f + grow, fill)
    }
    if (!back) {
        fill.color = 0xFF3A2A22.toInt()
        EmuKit.rect.set(cx - s * 0.17f, feet - s * 0.97f, cx + s * 0.17f, feet - s * 0.8f)
        c.drawArc(EmuKit.rect, 180f, 180f, true, fill)
        fill.color = 0xFF1B1F27.toInt()
        c.drawCircle(cx - s * 0.06f, feet - s * 0.77f, s * 0.02f, fill)
        c.drawCircle(cx + s * 0.06f, feet - s * 0.77f, s * 0.02f, fill)
        fill.color = 0xFFE0533F.toInt()
        c.drawRect(cx - s * 0.2f, feet - s * 0.62f, cx + s * 0.2f, feet - s * 0.56f, fill)
        fill.color = 0xFF2F3B52.toInt()
        c.drawRect(cx - s * 0.02f, feet - s * 0.2f, cx + s * 0.02f, feet, fill)
        fill.color = AMBER
        c.drawCircle(cx, feet - s * 0.42f, s * 0.05f, fill)
    }
    c.restore()
    stroke.color = alpha(0xFF000000.toInt(), 0.12f)
    stroke.strokeWidth = 1f * d
    c.drawLine(cx - s * 0.25f, feet + s * 0.01f, cx + s * 0.25f, feet + s * 0.01f, stroke)
}
