// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Rect
import android.graphics.RectF
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin

/*
 * DS / 3DS screen previews: layouts, swapping, aspect, crop, the docked second screen, the DS renderer
 * and internal resolution, and the 3DS graphics API. Everything is drawn on the two handheld screens.
 */

/**
 * A landscape phone running a 3DS (or DS) game in a screen layout; the two sides differ by layout or by
 * which screen is the prominent one. The touch screen gets tapped wherever it ends up.
 */
internal class HandheldLayoutDrawer(
    private val before: Int,
    private val after: Int,
    private val swapBefore: Boolean = false,
    private val swapAfter: Boolean = false,
    private val ds: Boolean = false
) : PreviewDrawer {
    override fun draw(c: Canvas, w: Float, h: Float, t: Float, after: Boolean, scene: MiniScene, density: Float) {
        Ck.begin(c, w, h, density, panel = true)
        val save = Hh.phone(c, w / 2f, h / 2f, Hh.phoneWidth(w, h))
        val s = Hh.phoneScreen
        Hh.r2.set(s.left + s.height() * 0.03f, s.top + s.height() * 0.03f, s.right - s.height() * 0.03f, s.bottom - s.height() * 0.03f)
        val box = RectF(Hh.r2)
        Hh.layout(box, if (after) this.after else before, if (after) swapAfter else swapBefore, ds)
        Hh.screens(c, t)
        c.restoreToCount(save)
        // When the two sides differ only by the swap, a badge marks the swapped one.
        if (after && swapAfter != swapBefore) {
            Xi.swapBadge(c, w / 2f + Hh.phoneWidth(w, h) * 0.47f, h * 0.5f - Hh.phoneWidth(w, h) / 2.05f * 0.5f, 10f * Ck.d)
        }
    }
}

/**
 * Aspect ratio: the 3DS screens side by side in their true shape with black bars (Auto), or stretched to
 * fill the whole phone screen, where the round sun and coins turn into ovals (Stretch).
 */
internal val handheldAspectDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val save = Hh.phone(c, w / 2f, h / 2f, Hh.phoneWidth(w, h))
    val s = RectF(Hh.phoneScreen)
    Hh.layout(s, Hh.L_SIDE, false)
    val tw = Hh.top.width()
    val th = Hh.top.height()
    val bw = Hh.bottom.width()
    val bh = Hh.bottom.height()
    if (after) {
        val split = s.left + s.width() * Hh.TOP_W / (Hh.TOP_W + Hh.BOT_W)
        Hh.top.set(s.left, s.top, split, s.bottom)
        Hh.bottom.set(split, s.top, s.right, s.bottom)
    }
    val topDst = RectF(Hh.top)
    val botDst = RectF(Hh.bottom)
    Hh.offscreen(c, "aspT", tw, th, topDst, Hh.smooth) { bc, b -> Hh.world(bc, b, t) }
    Hh.offscreen(c, "aspB", bw, bh, botDst, Hh.smooth) { bc, b -> Hh.touch(bc, b, t) }
    Hh.touchTap(c, botDst, t)
    c.restoreToCount(save)
}

/**
 * Display crop: the game's output (both 3DS screens) has a few garbage pixels along its outer edges. With
 * 0 px they stay; with cropping the edge band is marked, trimmed and the rest scaled back up to fill.
 */
internal class HandheldCropDrawer : PreviewDrawer {
    private var bmp: Bitmap? = null
    private var bc: Canvas? = null
    private val src = Rect()
    private val frame = RectF()
    private val local = RectF()

    override fun draw(c: Canvas, w: Float, h: Float, t: Float, after: Boolean, scene: MiniScene, density: Float) {
        Ck.begin(c, w, h, density, panel = true)
        Hh.r2.set(w * 0.1f, h * 0.07f, w * 0.9f, h * 0.93f)
        Hh.stacked(Hh.r2, ds = false, gapK = 0f)
        frame.set(Hh.top.left, Hh.top.top, Hh.top.right, Hh.bottom.bottom)
        val fw = frame.width().toInt().coerceAtLeast(8)
        val fh = frame.height().toInt().coerceAtLeast(8)
        var b = bmp
        if (b == null || b.width != fw || b.height != fh) {
            b = Bitmap.createBitmap(fw, fh, Bitmap.Config.ARGB_8888)
            bmp = b
            bc = Canvas(b)
        }
        val oc = bc!!
        oc.drawColor(0xFF000000.toInt())
        // The frame in its own coordinates.
        val dx = -frame.left
        val dy = -frame.top
        local.set(Hh.top); local.offset(dx, dy)
        val topL = RectF(local)
        local.set(Hh.bottom); local.offset(dx, dy)
        val botL = RectF(local)
        Hh.world(oc, topL, t)
        Hh.touch(oc, botL, t)
        // Garbage along the outer edges of the picture.
        val e = fh * 0.035f
        val cols = 40
        GfxGlitch.garbage(oc, Hh.r.apply { set(topL.left, topL.top, topL.right, topL.top + e) }, t, cols, 1, 3)
        GfxGlitch.garbage(oc, Hh.r.apply { set(topL.left, topL.top, topL.left + e, topL.bottom) }, t, 1, 14, 9)
        GfxGlitch.garbage(oc, Hh.r.apply { set(topL.right - e, topL.top, topL.right, topL.bottom) }, t, 1, 14, 17)
        GfxGlitch.garbage(oc, Hh.r.apply { set(botL.left, botL.bottom - e, botL.right, botL.bottom) }, t, cols, 1, 23)
        GfxGlitch.garbage(oc, Hh.r.apply { set(botL.left, botL.top, botL.left + e, botL.bottom) }, t, 1, 14, 31)
        GfxGlitch.garbage(oc, Hh.r.apply { set(botL.right - e, botL.top, botL.right, botL.bottom) }, t, 1, 14, 41)

        // How far the crop has gone: 0 shows everything, 1 is trimmed and scaled to fill.
        val p = Ck.frac(t / 4.5f)
        val k = if (after) Ck.ease((p - 0.3f) / 0.25f) else 0f
        val mark = if (after) Ck.window(p, 0.05f, 0.5f, 0.08f) else 0f
        val ce = e * 1.15f
        // The picture is centred: the top screen is wider than the lower one, so the frame is cropped
        // around the screens themselves; crop each screen's outer edge.
        drawCropped(c, b, topL, Hh.top, ce * k, top = true)
        drawCropped(c, b, botL, Hh.bottom, ce * k, top = false)
        if (mark > 0f) {
            // The band that will be cut, hatched in amber.
            Ck.stroke.color = Ck.alpha(Ck.AMBER, mark)
            Ck.stroke.strokeWidth = 1.6f * Ck.d
            Ck.stroke.pathEffect = Ck.dashed()
            val sx = Hh.top.width() / topL.width()
            val inset = ce * sx
            c.drawRect(Hh.top.left + inset, Hh.top.top + inset, Hh.top.right - inset, Hh.top.bottom, Ck.stroke)
            c.drawRect(Hh.bottom.left + inset, Hh.bottom.top, Hh.bottom.right - inset, Hh.bottom.bottom - inset, Ck.stroke)
            Ck.stroke.pathEffect = null
            Ck.fill.color = Ck.alpha(Ck.AMBER, 0.28f * mark)
            c.drawRect(Hh.top.left, Hh.top.top, Hh.top.right, Hh.top.top + inset, Ck.fill)
            c.drawRect(Hh.top.left, Hh.top.top + inset, Hh.top.left + inset, Hh.top.bottom, Ck.fill)
            c.drawRect(Hh.top.right - inset, Hh.top.top + inset, Hh.top.right, Hh.top.bottom, Ck.fill)
            c.drawRect(Hh.bottom.left, Hh.bottom.bottom - inset, Hh.bottom.right, Hh.bottom.bottom, Ck.fill)
            c.drawRect(Hh.bottom.left, Hh.bottom.top, Hh.bottom.left + inset, Hh.bottom.bottom - inset, Ck.fill)
            c.drawRect(Hh.bottom.right - inset, Hh.bottom.top, Hh.bottom.right, Hh.bottom.bottom - inset, Ck.fill)
        }
        // Thin outline of the screens.
        Ck.stroke.color = 0x40FFFFFF
        Ck.stroke.strokeWidth = Ck.d
        c.drawRect(Hh.top, Ck.stroke)
        c.drawRect(Hh.bottom, Ck.stroke)
    }

    /** Draws the part of the offscreen frame under [part] into [dst], trimmed by [cut] at its outer edges. */
    private fun drawCropped(c: Canvas, b: Bitmap, part: RectF, dst: RectF, cut: Float, top: Boolean) {
        val l = part.left + cut
        val r = part.right - cut
        val tp = if (top) part.top + cut else part.top
        val bt = if (top) part.bottom else part.bottom - cut
        src.set(l.toInt(), tp.toInt(), r.toInt(), bt.toInt())
        c.drawBitmap(b, src, dst, Hh.smooth)
    }
}

/**
 * Second-screen panel width: the phone shows the upper screen as the game, and the lower screen in a
 * pull-out panel docked on the right; a narrow panel leaves the game big, a wide one makes the touch
 * screen easier to read and the game smaller.
 */
internal val handheldPanelWidthDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val save = Hh.phone(c, w / 2f, h / 2f, Hh.phoneWidth(w, h))
    val s = RectF(Hh.phoneScreen)
    val share = if (after) 0.6f else 0.3f
    val split = s.right - s.width() * share
    // Main area: the upper screen, as large as it fits.
    Hh.r2.set(s.left + s.height() * 0.04f, s.top, split - s.height() * 0.04f, s.bottom)
    Hh.layout(RectF(Hh.r2), Hh.L_SINGLE, false)
    Hh.world(c, Hh.top, t)
    // The docked panel with its grip.
    Hh.r.set(split, s.top, s.right, s.bottom)
    Ck.fill.color = 0xFF16202D.toInt()
    c.drawRect(Hh.r, Ck.fill)
    Ck.stroke.color = Ck.alpha(Ck.TEAL, 0.7f)
    Ck.stroke.strokeWidth = 1.6f * Ck.d
    c.drawLine(split, s.top, split, s.bottom, Ck.stroke)
    Ck.fill.color = Ck.alpha(Ck.TEAL, 0.85f)
    Hh.r.set(split - 2.5f * Ck.d, s.centerY() - s.height() * 0.12f, split + 2.5f * Ck.d, s.centerY() + s.height() * 0.12f)
    c.drawRoundRect(Hh.r, 2.5f * Ck.d, 2.5f * Ck.d, Ck.fill)
    val m = s.height() * 0.06f
    Hh.r2.set(split + m, s.top + m, s.right - m, s.bottom - m)
    val k = min(Hh.r2.width() / Hh.BOT_W, Hh.r2.height() / Hh.BOT_H)
    val bw = Hh.BOT_W * k
    val bh = Hh.BOT_H * k
    val box = RectF(Hh.r2.centerX() - bw / 2f, Hh.r2.centerY() - bh / 2f, Hh.r2.centerX() + bw / 2f, Hh.r2.centerY() + bh / 2f)
    Hh.touch(c, box, t)
    Hh.touchTap(c, box, t)
    c.restoreToCount(save)
    // The width as a share of the phone screen.
    val pw = Hh.phoneWidth(w, h)
    val y = h / 2f + pw / 2.05f / 2f + 2f * Ck.d
    val ty = min(h - 10f * Ck.d, y + 8f * Ck.d)
    Ck.stroke.color = Ck.alpha(Ck.AMBER, 0.85f)
    Ck.stroke.strokeWidth = 1.6f * Ck.d
    val l = split
    val r = s.right
    c.drawLine(l, ty, r, ty, Ck.stroke)
    c.drawLine(l, ty - 3f * Ck.d, l, ty + 3f * Ck.d, Ck.stroke)
    c.drawLine(r, ty - 3f * Ck.d, r, ty + 3f * Ck.d, Ck.stroke)
}

/** Pixel hearts in the corner of a DS / 3DS upper screen: 2D artwork that looks the same at any resolution. */
private val HEART = arrayOf(
    "0110110",
    "1111111",
    "1111111",
    "0111110",
    "0011100",
    "0001000"
)

private fun pixelHearts(c: Canvas, box: RectF, count: Int) {
    val px = box.height() / 44f
    val y0 = box.top + px * 3f
    for (n in 0 until count) {
        val x0 = box.left + px * 3f + n * px * 9f
        for (row in HEART.indices) for (col in 0 until 7) {
            if (HEART[row][col] != '1') continue
            Ck.fill.color = if (row == 1 && col == 1) 0xFFFFD0D0.toInt() else 0xFFFF5A5A.toInt()
            c.drawRect(x0 + col * px, y0 + row * px, x0 + (col + 1) * px, y0 + (row + 1) * px, Ck.fill)
        }
    }
}

/**
 * DS renderer: Software draws the 3D picture on the CPU at the DS's own 256×192 (jagged); Vulkan draws it on
 * the GPU, where it can be rendered sharper. The 2D hearts and the touch screen look the same either way.
 */
internal val dsRendererDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    Hh.layout(RectF(w * 0.04f, h * 0.3f, w * 0.96f, h * 0.96f), Hh.L_SIDE, false, ds = true)
    val top = RectF(Hh.top)
    val bottom = RectF(Hh.bottom)
    Hh.bezel(c, top)
    Hh.bezel(c, bottom)
    if (after) Hh.world(c, top, t) else Hh.lowWorld(c, "dsSw", top, t, 0.22f)
    pixelHearts(c, top, 3)
    Hh.touch(c, bottom, t)
    // The processor that draws the 3D picture, above it.
    val color = if (after) Ck.TEAL else Ck.AMBER
    val size = min(h * 0.15f, top.top * 0.62f)
    val cx = top.centerX() - size * 0.5f
    val cy = top.top * 0.5f
    GfxIcons.chip(c, cx, cy, size, color, gpu = after, spin = t * 6f)
    Ck.label(c, if (after) "GPU" else "CPU", cx + size * 0.95f, cy, max(9f * Ck.d, size * 0.42f), color, android.graphics.Paint.Align.LEFT)
}

/**
 * DS internal resolution: the DS's upper screen close up, its 3D picture jagged at Native or smooth at 4x; the
 * pixel-art hearts are 2D and look the same either way.
 */
internal val dsUpscaleDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val th = min(h * 0.82f, w * 0.86f * Hh.DS_H / Hh.DS_W)
    val tw = th * Hh.DS_W / Hh.DS_H
    val top = RectF(w / 2f - tw / 2f, h / 2f - th / 2f, w / 2f + tw / 2f, h / 2f + th / 2f)
    Hh.bezel(c, top)
    if (after) Hh.world(c, top, t) else Hh.lowWorld(c, "dsUp", top, t, 0.2f)
    pixelHearts(c, top, 3)
}

/**
 * 3DS internal resolution: the 3D screen rendered at 1× (jagged edges on the road, trees and hero) or at 3×
 * (clean edges), with the GPU working harder for it.
 */
internal val n3dsResolutionDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val th = min(h * 0.8f, w * 0.86f * Hh.TOP_H / Hh.TOP_W)
    val tw = th * Hh.TOP_W / Hh.TOP_H
    val top = RectF(w / 2f - tw / 2f, h / 2f - th / 2f, w / 2f + tw / 2f, h / 2f + th / 2f)
    Hh.bezel(c, top)
    if (after) Hh.world(c, top, t) else Hh.lowWorld(c, "n3Res", top, t, 0.26f)
    // GPU load in the lower corner of each side.
    val load = if (after) 0.82f + 0.05f * sin(t * 3f) else 0.3f + 0.04f * sin(t * 3f)
    val color = if (after) Ck.AMBER else Ck.GREEN
    val hw = 34f * Ck.d
    val hh = 12f * Ck.d
    val cx = if (after) top.right - 8f * Ck.d - hw else top.left + 8f * Ck.d + hw
    val cy = top.bottom - 8f * Ck.d - hh
    GfxIcons.plate(c, cx, cy, hw, hh, Ck.d)
    GfxIcons.chip(c, cx - hw + 12f * Ck.d, cy, 11f * Ck.d, color, gpu = true, spin = t * (if (after) 14f else 5f))
    GfxIcons.meter(c, cx - hw + 25f * Ck.d, cy - 2.5f * Ck.d, hw * 2f - 31f * Ck.d, 5f * Ck.d, load, color)
}

/**
 * Graphics API: the 3DS GPU's work goes through OpenGL in one queue, or through Vulkan, which feeds the phone's
 * GPU over several queues at once, to the picture on the right.
 */
internal val n3dsGraphicsApiDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val u = h / 100f
    val color = if (after) Ck.TEAL else Ck.BLUE
    // The output: a small upper screen on the right.
    val sh = h * 0.36f
    val sw = sh * Hh.TOP_W / Hh.TOP_H
    val screen = RectF(w - u * 6f - sw, h / 2f - sh / 2f, w - u * 6f, h / 2f + sh / 2f)
    Hh.bezel(c, screen)
    Hh.world(c, screen, t)
    // The emulated 3DS GPU on the left.
    val chipX = u * 6f + h * 0.1f
    val chipY = h / 2f
    EmuKit.chip(c, chipX, chipY, h * 0.2f, Ck.INK, "3DS", u)
    // The API in the middle.
    val ax = (chipX + h * 0.1f + screen.left) / 2f
    val name = if (after) "Vulkan" else "OpenGL"
    Ck.text.textSize = 11f * Ck.d
    val nw = Ck.text.measureText(name) / 2f + 9f * Ck.d
    Hh.r.set(ax - nw, chipY - h * 0.25f, ax + nw, chipY + h * 0.25f)
    Ck.card(c, Hh.r.left, Hh.r.top, Hh.r.right, Hh.r.bottom, 8f * Ck.d, rim = color)
    Ck.label(c, name, ax, Hh.r.top + 10f * Ck.d, 11f * Ck.d, color)
    // Queues: one for OpenGL, three for Vulkan, each with work packets flowing to the picture.
    val lanes = if (after) 3 else 1
    val x1 = chipX + h * 0.13f
    val x2 = screen.left - u * 2f
    for (i in 0 until lanes) {
        val ly = chipY + (i - (lanes - 1) / 2f) * h * 0.11f + h * 0.03f
        Ck.stroke.color = Ck.alpha(color, 0.25f)
        Ck.stroke.strokeWidth = 2f * Ck.d
        c.drawLine(x1, ly, x2, ly, Ck.stroke)
        for (j in 0 until 3) {
            val p = Ck.frac(t * 0.55f + j / 3f + i * 0.21f)
            Hh.packet(c, x1, ly, x2, ly, p, 3.2f * Ck.d, color)
        }
    }
}
