// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import com.sbro.emucored.ui.common.helppreview.GfxKit.AMBER
import com.sbro.emucored.ui.common.helppreview.GfxKit.INK
import com.sbro.emucored.ui.common.helppreview.GfxKit.NO_AA
import com.sbro.emucored.ui.common.helppreview.GfxKit.PLAIN
import com.sbro.emucored.ui.common.helppreview.GfxKit.TEAL
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.sin

// ECD picture-quality options shown on the picked game scene or on the GameCube-style world: filtering,
// anti-aliasing, internal resolution, the copy filter, colour depth, fog, widescreen, aspect, V-Sync,
// EFB copy scale, EFB format changes and vertex rounding.

private val shotA = GfxShot(1f)
private val shotB = GfxShot(1f)
private val shotHalfA = GfxShot(0.5f)
private val shotHalfB = GfxShot(0.5f)
private val shotThird = GfxShot(0.34f)
private val shotCopy = GfxShot(0.2f)
private val ANISO_OFF = SceneOptions(floor = FloorBlur.Anisotropic)

/** A loupe that glides left and right across the divider, so each side magnifies its own picture. */
private fun glideX(w: Float, t: Float, reach: Float = 0.22f) = w * (0.5f + reach * sin(t * 0.55f))

/** Where the loupe looks on the scene: the car, the hero or the rifle near the bottom middle. */
private fun lowY(h: Float) = h * 0.8f

/** Anisotropic filtering: the far road and grass smear at 1×; at 16× they stay sharp to the horizon. */
internal val dgAnisotropy = PreviewDrawer { c, w, h, t, after, scene, d ->
    val b = (if (after) shotA else shotB).get(scene, w, h, t, if (after) PLAIN else ANISO_OFF)
    Dg.bitmap(c, b, 0f, 0f, w, h, GfxKit.smooth)
    val ly = GfxKit.horizon(scene, h) + h * 0.07f
    Dg.loupe(c, glideX(w, t, 0.12f), ly, h * 0.16f, 2.8f, d, after) { Dg.bitmap(it, b, 0f, 0f, w, h, GfxKit.smooth) }
}

/** MSAA: polygon edges at the console's resolution are stair-stepped; 4× MSAA smooths them. */
internal val dgMsaa = PreviewDrawer { c, w, h, t, after, scene, d ->
    val b = if (after) shotHalfA.get(scene, w, h, t, PLAIN) else shotHalfB.get(scene, w, h, t, NO_AA)
    val paint = if (after) GfxKit.smooth else GfxKit.nearest
    Dg.bitmap(c, b, 0f, 0f, w, h, paint)
    Dg.loupe(c, glideX(w, t), lowY(h), h * 0.17f, 2.6f, d, after) { Dg.bitmap(it, b, 0f, 0f, w, h, paint) }
}

/** Internal resolution: 1× is the console's own size scaled up and soft; 3× renders crisp geometry. */
internal val dgResolution = PreviewDrawer { c, w, h, t, after, scene, d ->
    val b = (if (after) shotA else shotThird).get(scene, w, h, t, PLAIN)
    Dg.bitmap(c, b, 0f, 0f, w, h, GfxKit.smooth)
    Dg.loupe(c, glideX(w, t), lowY(h), h * 0.17f, 2.4f, d, after) { Dg.bitmap(it, b, 0f, 0f, w, h, GfxKit.smooth) }
}

/** Texture filtering: forced nearest keeps blocky texels; forced linear blends them smooth. */
internal val dgTextureFiltering = PreviewDrawer { c, w, h, t, after, scene, _ ->
    scene.drawTextureCloseup(c, w, h, t, filtered = after)
}

/**
 * Copy filter: with the console's copy filter (Off), each line is blended with its neighbours and the picture
 * goes soft; disabling it (On) keeps it crisp.
 */
internal val dgCopyFilter = PreviewDrawer { c, w, h, t, after, scene, d ->
    val b = shotA.get(scene, w, h, t, PLAIN)
    if (after) {
        Dg.bitmap(c, b, 0f, 0f, w, h, GfxKit.smooth)
        Dg.loupe(c, glideX(w, t), lowY(h), h * 0.17f, 2.6f, d, true) { Dg.bitmap(it, b, 0f, 0f, w, h, GfxKit.smooth) }
    } else {
        drawSoftened(c, b, w, h, d)
        Dg.loupe(c, glideX(w, t), lowY(h), h * 0.17f, 2.6f, d, false) { drawSoftened(it, b, w, h, d) }
    }
}

/** The picture blended with copies a line or two above and below: the vertical copy filter. */
private fun drawSoftened(c: Canvas, b: Bitmap, w: Float, h: Float, d: Float) {
    Dg.bitmap(c, b, 0f, 0f, w, h, GfxKit.smooth)
    val p = GfxKit.fx
    for ((dy, a) in SOFT_TAPS) {
        p.alpha = a
        Dg.bitmap(c, b, 0f, dy * d, w, h + dy * d, p)
    }
    GfxKit.fxDone()
}

private val SOFT_TAPS = listOf(-1.6f to 110, 1.6f to 110, -3.2f to 45, 3.2f to 45)

private var ditherBmp: Bitmap? = null
private var ditherPx = IntArray(0)
private var ditherT = Float.NaN
private var ditherStyle: SceneStyle? = null

/**
 * Force 24-bit colour: Off renders with the console's lower colour depth and a dither pattern (bands in the sky,
 * a fine grid everywhere); On renders full colour.
 */
internal val dgTrueColor = PreviewDrawer { c, w, h, t, after, scene, d ->
    val b = shotA.get(scene, w, h, t, PLAIN)
    val shown = if (after) b else dithered(b, t, scene.style)
    Dg.bitmap(c, shown, 0f, 0f, w, h, GfxKit.nearest)
    Dg.loupe(c, glideX(w, t), h * 0.3f, h * 0.17f, 3f, d, after) { Dg.bitmap(it, shown, 0f, 0f, w, h, GfxKit.nearest) }
}

private fun dithered(src: Bitmap, t: Float, style: SceneStyle): Bitmap {
    val n = src.width * src.height
    var out = ditherBmp
    if (out == null || out.width != src.width || out.height != src.height) {
        out = Bitmap.createBitmap(src.width, src.height, Bitmap.Config.ARGB_8888)
        ditherBmp = out
        ditherT = Float.NaN
    }
    if (t == ditherT && style == ditherStyle) return out
    if (ditherPx.size < n) ditherPx = IntArray(n)
    src.getPixels(ditherPx, 0, src.width, 0, 0, src.width, src.height)
    val levels = 9f
    val step = 255f / levels
    for (y in 0 until src.height) {
        val row = y * src.width
        for (x in 0 until src.width) {
            val i = row + x
            val p = ditherPx[i]
            val th = (MiniScene.BAYER[(y and 3) * 4 + (x and 3)] + 0.5f) / 16f - 0.5f
            fun q(v: Int): Int = (floor(v / step + 0.5f + th) * step).toInt().coerceIn(0, 255)
            ditherPx[i] = (0xFF shl 24) or (q((p shr 16) and 0xFF) shl 16) or (q((p shr 8) and 0xFF) shl 8) or q(p and 0xFF)
        }
    }
    out.setPixels(ditherPx, 0, src.width, 0, 0, src.width, src.height)
    ditherT = t
    ditherStyle = style
    return out
}

/**
 * Disable fog: with fog (Off) the distance melts into haze and the world fades in gently; disabled (On), far
 * trees and pillars are crisp but pop in at the draw distance and the end of the world shows as a dark band.
 */
internal val dgDisableFog = PreviewDrawer { c, w, h, t, after, _, _ ->
    GcWorld.draw(c, 0f, 0f, w, h, t, fog = if (after) 0f else 1f)
}

/**
 * Widescreen hack: Off shows the game's own 4:3 view; On widens the 3D view so more world shows at the sides
 * (the dashed lines mark the old edges), but objects the game thinks are off-screen vanish there and the
 * 2D HUD is stretched sideways.
 */
internal val dgWidescreenHack = PreviewDrawer { c, w, h, t, after, _, d ->
    val half43 = h * 2f / 3f
    if (!after) {
        GcWorld.draw(c, w / 2f - half43, 0f, w / 2f + half43, h, t)
        return@PreviewDrawer
    }
    val f = h * 0.9f
    GcWorld.draw(c, 0f, 0f, w, h, t, cullTan = half43 / f, hudStretch = (w / 2f) / half43)
    val st = EmuKit.stroke
    st.color = 0x8CFFFFFF.toInt()
    st.strokeWidth = 1.2f * d
    st.strokeCap = Paint.Cap.BUTT
    Dg.dashLine(c, w / 2f - half43, 0f, w / 2f - half43, h, 4f * d, t * 0.6f)
    Dg.dashLine(c, w / 2f + half43, 0f, w / 2f + half43, h, 4f * d, t * 0.6f)
    st.strokeCap = Paint.Cap.ROUND
}

/** A scene rendered at an exact pixel size (for a 4:3 picture inside a 16:9 panel). */
private class SizedShot {
    private var bmp: Bitmap? = null
    private var cv: Canvas? = null
    private var lastT = Float.NaN
    private var lastStyle: SceneStyle? = null

    fun get(scene: MiniScene, w: Float, h: Float, t: Float): Bitmap {
        val bw = max(8, w.toInt())
        val bh = max(8, h.toInt())
        var b = bmp
        if (b == null || b.width != bw || b.height != bh) {
            b = Bitmap.createBitmap(bw, bh, Bitmap.Config.ARGB_8888)
            bmp = b
            cv = Canvas(b)
            lastT = Float.NaN
        }
        if (t != lastT || scene.style != lastStyle) {
            cv!!.drawColor(0xFF000000.toInt())
            scene.draw(cv!!, bw.toFloat(), bh.toFloat(), t, PLAIN)
            lastT = t
            lastStyle = scene.style
        }
        return b
    }
}

private val shot43 = SizedShot()

/** Aspect ratio: 4:3 shows the game's picture in its own shape; forcing 16:9 stretches the same picture wide. */
internal val dgAspectRatio = PreviewDrawer { c, w, h, t, after, scene, _ ->
    val bw = h * 4f / 3f
    val b = shot43.get(scene, bw, h, t)
    if (after) Dg.bitmap(c, b, 0f, 0f, w, h, GfxKit.smooth)
    else Dg.bitmap(c, b, (w - bw) / 2f, 0f, (w + bw) / 2f, h, GfxKit.smooth)
}

private val FAST_PAN = SceneOptions(carSpeed = 3.2f)

/** V-Sync: without it a new frame replaces the old one mid-scan and the picture tears; with it frames are whole. */
internal val dgVsync = PreviewDrawer { c, w, h, t, after, scene, d ->
    val o = FAST_PAN.copy(pan = t * w * 0.75f)
    if (after) {
        scene.draw(c, w, h, t, o)
        return@PreviewDrawer
    }
    val tear = h * (0.22f + 0.56f * Dg.frac(t * 0.83f))
    c.save(); c.clipRect(0f, 0f, w, tear)
    scene.draw(c, w, h, t, o)
    c.restore()
    val old = t - 1f / 24f
    c.save(); c.clipRect(0f, tear, w, h)
    scene.draw(c, w, h, old, o.copy(pan = old * w * 0.75f))
    c.restore()
    // A faint highlight along the tear line.
    EmuKit.stroke.color = 0x55FFFFFF
    EmuKit.stroke.strokeWidth = 1f * d
    c.drawLine(0f, tear, w, tear, EmuKit.stroke)
}

/**
 * Scaled EFB copy, at 3× internal resolution: the mirror is made from an EFB copy. Off makes the copy at the
 * console's own size, so the mirror is blocky in a sharp picture; On copies at 3× and the mirror is as sharp
 * as the rest.
 */
internal val dgScaledEfbCopy = PreviewDrawer { c, w, h, t, after, scene, d ->
    val main = shotA.get(scene, w, h, t, PLAIN)
    Dg.bitmap(c, main, 0f, 0f, w, h, GfxKit.smooth)
    val copy = if (after) main else shotCopy.get(scene, w, h, t, PLAIN)
    dgMirror(c, w, h, d, copy, if (after) GfxKit.smooth else GfxKit.nearest)
    val hw = 26f * d
    val hh = 11f * d
    val cx = Dg.cornerBadge(c, w, d, after, hw, hh)
    Dg.token(c, if (after) "EFB 3×" else "EFB 1×", cx, Dg.badgeY(d, hh), 10f * d, if (after) TEAL else AMBER)
}

/** The bright parts only (as a bloom pass), with red, green and blue rotated: what a wrong pixel format looks like. */
private val wrongGlow = GfxKit.combined(
    GfxKit.contrast(2.6f, -200f),
    android.graphics.ColorMatrix(floatArrayOf(
        0.15f, 0.2f, 1.0f, 0f, 0f,
        1.0f, 0.15f, 0.1f, 0f, 0f,
        0.2f, 1.0f, 0.15f, 0f, 0f,
        0f, 0f, 0f, 1f, 0f
    ))
)

/**
 * Ignore format changes: the game switches the EFB to a format with alpha for its glow pass. Off follows the
 * switch and the glow is soft and warm; On keeps the old format, so the glow comes out blocky and in the wrong
 * colours.
 */
internal val dgIgnoreFormatChanges = PreviewDrawer { c, w, h, t, after, scene, d ->
    scene.draw(c, w, h, t, PLAIN)
    if (!after) {
        GfxPost.bloom(c, scene, w, h, t, 0.85f)
    } else {
        // The glow pass lands in the wrong format: hard blocks in swapped colours.
        val b = GfxShots.tiny.get(scene, w, h, t)
        val p = GfxKit.fx
        p.colorFilter = wrongGlow
        p.isFilterBitmap = false
        p.xfermode = GfxKit.addMode
        p.alpha = 235
        Dg.bitmap(c, b, 0f, 0f, w, h, p)
        GfxKit.fxDone()
    }
    val hw = 30f * d
    val hh = 11f * d
    val cx = Dg.cornerBadge(c, w, d, after, hw, hh)
    Dg.token(c, if (after) "RGB8" else "RGBA6", cx, Dg.badgeY(d, hh), 10f * d, if (after) AMBER else TEAL)
}

/**
 * Vertex rounding, at 3× internal resolution: the HUD is built from 2D sprite tiles; without rounding they land
 * between pixels and thin seams flicker through it, with rounding the tiles meet exactly.
 */
internal val dgVertexRounding = PreviewDrawer { c, w, h, t, after, scene, d ->
    scene.draw(c, w, h, t, PLAIN)
    val r = GfxKit.rect2
    GfxHud.bounds(w, h, r)
    // Lower the panel a little so it clears the side labels.
    r.offset(0f, h * 0.06f)
    val cols = 5
    val rows = 2
    val frame = floor(t * 12f).toInt()
    for (j in 0 until rows) for (i in 0 until cols) {
        val x0 = r.left + r.width() * i / cols
        val x1 = r.left + r.width() * (i + 1) / cols
        val y0 = r.top + r.height() * j / rows
        val y1 = r.top + r.height() * (j + 1) / rows
        c.save()
        c.clipRect(x0, y0, x1, y1)
        if (!after) {
            val jx = if ((i * 3 + j + frame) % 4 == 0) 1.6f * d else 0f
            val jy = if ((i + j * 2 + frame) % 5 == 0) 1.2f * d else 0f
            c.translate(jx, jy)
        }
        GfxHud.draw(c, r, t, 1.4f * d)
        c.restore()
    }
    if (!after) {
        val st = GfxKit.stroke
        st.strokeCap = Paint.Cap.BUTT
        st.strokeWidth = max(1f, 1.7f * d)
        for (i in 1 until cols) {
            val x = r.left + r.width() * i / cols
            st.color = if ((i + frame) % 3 == 0) 0xF0FFFFFF.toInt() else 0xA0FFE9B0.toInt()
            c.drawLine(x, r.top, x, r.bottom, st)
        }
        for (j in 1 until rows) {
            val y = r.top + r.height() * j / rows
            st.color = if (frame % 2 == 0) 0xE0FFFFFF.toInt() else 0x80FFFFFF.toInt()
            c.drawLine(r.left, y, r.right, y, st)
        }
        st.strokeCap = Paint.Cap.ROUND
    }
    val hw = 16f * d
    val hh = 11f * d
    val cx = Dg.cornerBadge(c, w, d, after, hw, hh)
    Dg.token(c, "3×", cx, Dg.badgeY(d, hh), 11f * d, INK)
}
