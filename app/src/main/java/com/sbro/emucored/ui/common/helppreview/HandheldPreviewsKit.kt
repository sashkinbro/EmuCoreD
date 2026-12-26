// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Bitmap
import android.graphics.BitmapShader
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.Path
import android.graphics.Rect
import android.graphics.RectF
import android.graphics.Shader
import kotlin.math.abs
import kotlin.math.ceil
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin

/*
 * Drawing kit for the DS / 3DS previews: a small handheld game world for the upper screen, a touch-screen
 * menu for the lower one, the open console, a landscape phone with the 3DS screen layouts, and a few
 * pieces (cartridge, SD card, server, waveform) the system and input previews share. Sizes come from the
 * rectangles they are drawn into; the paints are Ck's.
 */
internal object Hh {
    // The real screen sizes, in console pixels.
    const val TOP_W = 400f
    const val TOP_H = 240f
    const val BOT_W = 320f
    const val BOT_H = 240f
    const val DS_W = 256f
    const val DS_H = 192f

    // Screen layouts, as the ECD layout option numbers them.
    const val L_DEFAULT = 0
    const val L_SINGLE = 1
    const val L_LARGE = 2
    const val L_SIDE = 3
    const val L_HYBRID = 5

    // The world's colours: a warm late-afternoon field under a blue sky.
    private const val SKY_HI = 0xFF2F5F93.toInt()
    private const val SKY_LO = 0xFFE9B884.toInt()
    private const val SUN = 0xFFFFD27A.toInt()
    private const val HILL_FAR = 0xFF557F9A.toInt()
    private const val HILL_NEAR = 0xFF3F7F62.toInt()
    private const val GRASS = 0xFF4B9258.toInt()
    private const val GRASS_DARK = 0xFF3A7A48.toInt()
    private const val ROAD = 0xFFCBA672.toInt()
    private const val ROAD_EDGE = 0xFFA9834F.toInt()
    private const val CANOPY = 0xFF2E7448.toInt()
    private const val CANOPY_HI = 0xFF4A9A5E.toInt()
    private const val TRUNK = 0xFF6E4A30.toInt()
    const val HERO = 0xFF5FD0C5.toInt()
    const val SCARF = 0xFFFF8C5A.toInt()
    const val COIN = 0xFFFFCF4A.toInt()

    // The touch screen's colours.
    const val PANEL = 0xFF132131.toInt()
    const val PANEL_HI = 0xFF1E3248.toInt()
    const val LAND = 0xFF3F7A57.toInt()
    const val WATER = 0xFF2A5679.toInt()

    val top = RectF()
    val bottom = RectF()
    val r = RectF()
    val r2 = RectF()
    val p = Path()
    private val p2 = Path()
    private val src = Rect()
    val smooth = Paint(Paint.FILTER_BITMAP_FLAG or Paint.ANTI_ALIAS_FLAG)
    val nearest = Paint().apply { isFilterBitmap = false; isAntiAlias = false }

    fun frac(v: Float) = v - floor(v)
    fun hash(i: Int): Float {
        val v = sin(i * 12.9898f + 78.233f) * 43758.547f
        return v - floor(v)
    }

    // ---------------------------------------------------------------------------------------------
    // The upper screen: a third-person walk down a country road.
    // ---------------------------------------------------------------------------------------------

    private var skyShader: Shader? = null
    private var skyTop = Float.NaN
    private var skyBottom = Float.NaN
    private val depth = FloatArray(8)

    /**
     * The 3D game world filling [box]: sky, sun, hills, a road rolling towards the viewer with trees and
     * coins, and the hero walking away from the camera. [pan] slides the camera sideways (pixels of the
     * box width), [speed] scales the walk, [hero] hides the character for close-ups.
     */
    fun world(c: Canvas, box: RectF, t: Float, pan: Float = 0f, speed: Float = 1f, hero: Boolean = true, coins: Boolean = true) {
        val f = Ck.fill
        val w = box.width()
        val h = box.height()
        if (w < 2f || h < 2f) return
        c.save()
        c.clipRect(box)
        val x0 = box.left
        val y0 = box.top
        val hz = y0 + h * 0.47f
        if (skyShader == null || skyTop != y0 || skyBottom != hz) {
            skyShader = LinearGradient(0f, y0, 0f, hz, SKY_HI, SKY_LO, Shader.TileMode.CLAMP)
            skyTop = y0
            skyBottom = hz
        }
        f.color = 0xFF000000.toInt()
        f.shader = skyShader
        c.drawRect(x0, y0, x0 + w, hz + 1f, f)
        f.shader = null
        // The sun with a soft halo.
        val sx = x0 + w * 0.74f - pan * 0.08f
        val sy = y0 + h * 0.2f
        val sr = h * 0.085f
        f.color = 0x30FFE2A0; c.drawCircle(sx, sy, sr * 1.9f, f)
        f.color = 0x40FFE2A0; c.drawCircle(sx, sy, sr * 1.4f, f)
        f.color = SUN; c.drawCircle(sx, sy, sr, f)
        // Two ridges of hills, the far one sliding slower.
        ridge(c, x0, w, hz, h * 0.11f, 2.3f, pan * 0.25f / w, HILL_FAR)
        ridge(c, x0, w, hz + h * 0.015f, h * 0.06f, 3.7f, pan * 0.5f / w + 0.4f, HILL_NEAR)
        // The field.
        f.color = GRASS
        c.drawRect(x0, hz, x0 + w, y0 + h, f)
        f.color = GRASS_DARK
        for (i in 0 until 4) {
            val s = frac(i / 4f + t * 0.35f * speed)
            val yy = hz + (y0 + h - hz) * s * s
            c.drawRect(x0, yy, x0 + w, yy + (y0 + h - hz) * (0.02f + 0.07f * s * s), f)
        }
        // The road to the vanishing point, shifted by the camera.
        val vx = x0 + w * 0.5f - pan * 0.15f
        val b = y0 + h
        val half = w * 0.33f
        p.reset()
        p.moveTo(vx - w * 0.012f, hz)
        p.lineTo(vx + w * 0.012f, hz)
        p.lineTo(vx + half - pan * 0.1f, b)
        p.lineTo(vx - half - pan * 0.1f, b)
        p.close()
        f.color = ROAD_EDGE
        c.drawPath(p, f)
        p.reset()
        p.moveTo(vx - w * 0.008f, hz)
        p.lineTo(vx + w * 0.008f, hz)
        p.lineTo(vx + half * 0.86f - pan * 0.1f, b)
        p.lineTo(vx - half * 0.86f - pan * 0.1f, b)
        p.close()
        f.color = ROAD
        c.drawPath(p, f)
        // Paving stripes rolling towards the viewer.
        f.color = 0x33FFFFFF
        for (i in 0 until 6) {
            val s = frac(i / 6f + t * 0.35f * speed)
            val s2 = s * s
            val yy = hz + (b - hz) * s2
            val hw = w * 0.012f + half * 0.04f * s2
            val cx = vx + (-pan * 0.1f) * s2
            c.drawRect(cx - hw, yy, cx + hw, yy + (b - hz) * 0.05f * s2 + 0.6f, f)
        }
        // Trees on both sides, far to near.
        val n = depth.size
        for (i in 0 until n) depth[i] = frac(i / n.toFloat() + t * 0.35f * speed * 0.5f + 0.03f)
        depth.sort()
        for (i in 0 until n) {
            val s = depth[i]
            val s2 = s * s
            if (s2 < 0.015f) continue
            val side = if ((i + floor(t * 0.175f * speed * n).toInt()) % 2 == 0) -1f else 1f
            val yy = hz + (b - hz) * s2
            val tx = vx + side * (w * 0.03f + w * 0.62f * s2) - pan * 0.1f * s2
            tree(c, tx, yy, h * 0.5f * s2 + h * 0.02f)
        }
        // Coins floating over the road.
        if (coins) {
            for (i in 0 until 3) {
                val s = frac(i / 3f + t * 0.35f * speed + 0.15f)
                val s2 = s * s
                if (s2 < 0.03f || s2 > 0.8f) continue
                val yy = hz + (b - hz) * s2 - h * 0.09f * s2 - h * 0.02f
                val cx = vx + (if (i % 2 == 0) -1f else 1f) * w * 0.08f * s2 - pan * 0.1f * s2
                coin(c, cx, yy, h * 0.06f * s2 + h * 0.008f, t * 5f + i)
            }
        }
        if (hero) hero(c, x0 + w * 0.5f, b - h * 0.06f, h * 0.2f, t * speed)
        c.restore()
    }

    private fun ridge(c: Canvas, x0: Float, w: Float, base: Float, amp: Float, freq: Float, phase: Float, color: Int) {
        p2.reset()
        p2.moveTo(x0, base + 1f)
        val steps = 24
        for (i in 0..steps) {
            val u = i / steps.toFloat()
            val a = (u + phase) * freq * 6.2832f
            val y = base - amp * (0.55f + 0.3f * sin(a) + 0.15f * sin(a * 2.3f + 1.3f))
            p2.lineTo(x0 + u * w, y)
        }
        p2.lineTo(x0 + w, base + 1f)
        p2.close()
        Ck.fill.color = color
        c.drawPath(p2, Ck.fill)
    }

    /** A round tree standing on (x, y), [s] tall. */
    fun tree(c: Canvas, x: Float, y: Float, s: Float) {
        val f = Ck.fill
        f.color = 0x33000000
        r.set(x - s * 0.3f, y - s * 0.05f, x + s * 0.3f, y + s * 0.05f)
        c.drawOval(r, f)
        f.color = TRUNK
        c.drawRect(x - s * 0.05f, y - s * 0.45f, x + s * 0.05f, y, f)
        f.color = CANOPY
        c.drawCircle(x, y - s * 0.65f, s * 0.32f, f)
        f.color = CANOPY_HI
        c.drawCircle(x - s * 0.09f, y - s * 0.74f, s * 0.16f, f)
    }

    /** A spinning gold coin. */
    fun coin(c: Canvas, x: Float, y: Float, s: Float, spin: Float) {
        val k = abs(cos(spin)) * 0.85f + 0.15f
        Ck.fill.color = 0xFFB98A1E.toInt()
        r.set(x - s * k, y - s, x + s * k, y + s)
        c.drawOval(r, Ck.fill)
        Ck.fill.color = COIN
        r.set(x - s * k * 0.78f, y - s * 0.82f, x + s * k * 0.78f, y + s * 0.82f)
        c.drawOval(r, Ck.fill)
    }

    /** The hero seen from behind: a round body, a head, a flapping scarf and stepping feet. */
    fun hero(c: Canvas, x: Float, foot: Float, s: Float, t: Float, color: Int = HERO) {
        val f = Ck.fill
        val step = sin(t * 9f)
        val bob = abs(step) * s * 0.04f
        f.color = 0x40000000
        r.set(x - s * 0.34f, foot - s * 0.06f, x + s * 0.34f, foot + s * 0.06f)
        c.drawOval(r, f)
        f.color = 0xFF2A3A4C.toInt()
        r.set(x - s * 0.26f, foot - s * 0.12f + step * s * 0.04f, x - s * 0.04f, foot + step * s * 0.03f)
        c.drawOval(r, f)
        r.set(x + s * 0.04f, foot - s * 0.12f - step * s * 0.04f, x + s * 0.26f, foot - step * s * 0.03f)
        c.drawOval(r, f)
        val by = foot - s * 0.38f - bob
        f.color = MiniScene.mix(color, 0xFF000000.toInt(), 0.25f)
        c.drawCircle(x, by + s * 0.02f, s * 0.29f, f)
        f.color = color
        c.drawCircle(x, by, s * 0.28f, f)
        // Scarf with a tail that waves in the wind.
        f.color = SCARF
        r.set(x - s * 0.26f, by - s * 0.3f, x + s * 0.26f, by - s * 0.18f)
        c.drawRoundRect(r, s * 0.06f, s * 0.06f, f)
        p2.reset()
        p2.moveTo(x + s * 0.12f, by - s * 0.26f)
        p2.lineTo(x + s * (0.42f + 0.05f * sin(t * 7f)), by - s * (0.12f + 0.08f * sin(t * 7f + 1f)))
        p2.lineTo(x + s * (0.38f + 0.05f * sin(t * 7f)), by - s * (0.02f + 0.08f * sin(t * 7f + 1f)))
        p2.lineTo(x + s * 0.05f, by - s * 0.2f)
        p2.close()
        c.drawPath(p2, f)
        val hy = by - s * 0.46f
        f.color = MiniScene.mix(color, 0xFFFFFFFF.toInt(), 0.18f)
        c.drawCircle(x, hy, s * 0.2f, f)
        f.color = 0xFF2A3A4C.toInt()
        r.set(x - s * 0.21f, hy - s * 0.22f, x + s * 0.21f, hy - s * 0.02f)
        c.drawArc(r, 180f, 180f, true, f)
    }

    // ---------------------------------------------------------------------------------------------
    // The lower screen: a map and four item slots, the kind of menu games keep on the touch screen.
    // ---------------------------------------------------------------------------------------------

    /** The touch-screen menu filling [box]; the selection walks over the slots unless [selected] fixes it. */
    fun touch(c: Canvas, box: RectF, t: Float, selected: Int = -2) {
        val f = Ck.fill
        val w = box.width()
        val h = box.height()
        if (w < 2f || h < 2f) return
        c.save()
        c.clipRect(box)
        f.color = PANEL
        c.drawRect(box, f)
        // The map.
        val m = h * 0.06f
        r2.set(box.left + m, box.top + m, box.right - m, box.top + h * 0.6f)
        f.color = WATER
        c.drawRoundRect(r2, h * 0.04f, h * 0.04f, f)
        f.color = LAND
        val mw = r2.width()
        val mh = r2.height()
        r.set(r2.left + mw * 0.06f, r2.top + mh * 0.14f, r2.left + mw * 0.55f, r2.bottom - mh * 0.12f)
        c.drawRoundRect(r, mh * 0.22f, mh * 0.22f, f)
        r.set(r2.left + mw * 0.48f, r2.top + mh * 0.3f, r2.right - mw * 0.08f, r2.bottom - mh * 0.2f)
        c.drawRoundRect(r, mh * 0.2f, mh * 0.2f, f)
        // The route and where the player is on it.
        Ck.stroke.color = 0xCCF4E3C0.toInt()
        Ck.stroke.strokeWidth = max(1f, h * 0.018f)
        Ck.stroke.pathEffect = Ck.dashed()
        val ax = r2.left + mw * 0.18f
        val ay = r2.bottom - mh * 0.28f
        val bx = r2.right - mw * 0.2f
        val by = r2.top + mh * 0.45f
        c.drawLine(ax, ay, bx, by, Ck.stroke)
        Ck.stroke.pathEffect = null
        f.color = SCARF
        c.drawCircle(bx, by, h * 0.03f, f)
        val k = Ck.ease(frac(t / 4f) * 1.2f)
        val px = ax + (bx - ax) * k
        val py = ay + (by - ay) * k
        f.color = Ck.alpha(HERO, 0.35f * (1f - frac(t * 1.5f)))
        c.drawCircle(px, py, h * (0.04f + 0.06f * frac(t * 1.5f)), f)
        f.color = HERO
        c.drawCircle(px, py, h * 0.035f, f)
        // The item slots.
        val sel = if (selected == -2) (floor(t * 0.8f).toInt() % 4) else selected
        val gap = w * 0.035f
        val sw = (w - 2f * m - 3f * gap) / 4f
        val sh = min(sw, h * 0.28f)
        val sy = box.bottom - m - sh
        for (i in 0 until 4) {
            val sx = box.left + m + i * (sw + gap)
            r.set(sx, sy, sx + sw, sy + sh)
            f.color = PANEL_HI
            c.drawRoundRect(r, sh * 0.18f, sh * 0.18f, f)
            if (i == sel) {
                Ck.stroke.color = Ck.TEAL
                Ck.stroke.strokeWidth = max(1f, h * 0.02f)
                c.drawRoundRect(r, sh * 0.18f, sh * 0.18f, Ck.stroke)
            }
            item(c, i, r.centerX(), r.centerY(), sh * 0.3f)
        }
        c.restore()
    }

    /** Item icons: a heart, a star, a gem and a key. */
    fun item(c: Canvas, kind: Int, x: Float, y: Float, s: Float) {
        val f = Ck.fill
        p2.reset()
        when (kind) {
            0 -> {
                p2.moveTo(x, y + s * 0.9f)
                p2.cubicTo(x - s * 1.3f, y - s * 0.1f, x - s * 0.6f, y - s * 1.1f, x, y - s * 0.35f)
                p2.cubicTo(x + s * 0.6f, y - s * 1.1f, x + s * 1.3f, y - s * 0.1f, x, y + s * 0.9f)
                f.color = 0xFFFF6B6B.toInt()
            }
            1 -> {
                for (k in 0 until 10) {
                    val a = -1.5708f + k * 0.62832f
                    val rr = if (k % 2 == 0) s else s * 0.45f
                    if (k == 0) p2.moveTo(x + cos(a) * rr, y + sin(a) * rr) else p2.lineTo(x + cos(a) * rr, y + sin(a) * rr)
                }
                f.color = COIN
            }
            2 -> {
                p2.moveTo(x, y - s)
                p2.lineTo(x + s * 0.8f, y - s * 0.2f)
                p2.lineTo(x, y + s)
                p2.lineTo(x - s * 0.8f, y - s * 0.2f)
                f.color = 0xFF62C8F0.toInt()
            }
            else -> {
                f.color = Ck.AMBER
                Ck.stroke.color = Ck.AMBER
                Ck.stroke.strokeWidth = s * 0.28f
                c.drawCircle(x - s * 0.45f, y, s * 0.38f, Ck.stroke)
                c.drawLine(x - s * 0.1f, y, x + s * 0.9f, y, Ck.stroke)
                c.drawLine(x + s * 0.6f, y, x + s * 0.6f, y + s * 0.35f, Ck.stroke)
                return
            }
        }
        p2.close()
        c.drawPath(p2, f)
    }

    // ---------------------------------------------------------------------------------------------
    // Offscreen pictures: the world at a chosen resolution, scaled into a rectangle.
    // ---------------------------------------------------------------------------------------------

    private class Shot {
        var bmp: Bitmap? = null
        var canvas: Canvas? = null
        val box = RectF()
    }

    private val shots = HashMap<String, Shot>()

    /**
     * Renders [draw] into an offscreen picture of [bw] x [bh] pixels (the box is 0,0..bw,bh) and draws it
     * stretched into [dst] with [paint]: low internal resolutions and stretched aspect ratios.
     */
    fun offscreen(c: Canvas, key: String, bw: Float, bh: Float, dst: RectF, paint: Paint, draw: (Canvas, RectF) -> Unit) {
        val iw = max(4, ceil(bw).toInt())
        val ih = max(4, ceil(bh).toInt())
        val s = shots.getOrPut(key) { Shot() }
        var b = s.bmp
        if (b == null || b.width != iw || b.height != ih) {
            b = Bitmap.createBitmap(iw, ih, Bitmap.Config.ARGB_8888)
            s.bmp = b
            s.canvas = Canvas(b)
        }
        val bc = s.canvas!!
        bc.drawColor(0xFF000000.toInt())
        s.box.set(0f, 0f, iw.toFloat(), ih.toFloat())
        draw(bc, s.box)
        src.set(0, 0, iw, ih)
        c.drawBitmap(b, src, dst, paint)
    }

    /** The world in [dst] rendered at [factor] of its size and scaled up without smoothing (jagged 3D). */
    fun lowWorld(c: Canvas, key: String, dst: RectF, t: Float, factor: Float, smoothUp: Boolean = false, pan: Float = 0f, hero: Boolean = true) {
        offscreen(c, key, dst.width() * factor, dst.height() * factor, dst, if (smoothUp) smooth else nearest) { bc, b ->
            world(bc, b, t, pan * factor, hero = hero)
        }
    }

    // ---------------------------------------------------------------------------------------------
    // Frames: screen bezels, the open console and the phone with a screen layout.
    // ---------------------------------------------------------------------------------------------

    /** A thin dark bezel around a screen rectangle. */
    fun bezel(c: Canvas, s: RectF, a: Float = 1f) {
        val e = max(1.5f * Ck.d, s.height() * 0.04f)
        r.set(s.left - e, s.top - e, s.right + e, s.bottom + e)
        Ck.fill.color = Ck.alpha(0xFF0A0F16.toInt(), a)
        c.drawRoundRect(r, e * 1.4f, e * 1.4f, Ck.fill)
        Ck.stroke.color = Ck.alpha(0x40FFFFFF, a)
        Ck.stroke.strokeWidth = Ck.d
        c.drawRoundRect(r, e * 1.4f, e * 1.4f, Ck.stroke)
    }

    /** Sets [top] and [bottom] to the DS / 3DS screens stacked as on the console, centred in [area]. */
    fun stacked(area: RectF, ds: Boolean, gapK: Float = 0.06f) {
        val tw = if (ds) DS_W else TOP_W
        val th = if (ds) DS_H else TOP_H
        val bw = if (ds) DS_W else BOT_W
        val bh = if (ds) DS_H else BOT_H
        val gap = th * gapK
        val k = min(area.width() / tw, area.height() / (th + bh + gap))
        val cx = area.centerX()
        val y = area.centerY() - (th + bh + gap) * k / 2f
        top.set(cx - tw * k / 2f, y, cx + tw * k / 2f, y + th * k)
        bottom.set(cx - bw * k / 2f, top.bottom + gap * k, cx + bw * k / 2f, top.bottom + gap * k + bh * k)
    }

    /**
     * The 3DS screens arranged in [scr] by a layout: [swap] makes the lower screen the prominent one.
     * A screen that is hidden gets an empty rectangle. [ds] uses the DS's two equal 4:3 screens.
     */
    fun layout(scr: RectF, kind: Int, swap: Boolean, ds: Boolean = false) {
        val tw = if (ds) DS_W else TOP_W
        val th = if (ds) DS_H else TOP_H
        val bw = if (ds) DS_W else BOT_W
        val bh = if (ds) DS_H else BOT_H
        // The prominent screen (pw x ph) and the other one (ow x oh).
        val pw = if (swap) bw else tw
        val ph = if (swap) bh else th
        val ow = if (swap) tw else bw
        val oh = if (swap) th else bh
        val prom = if (swap) bottom else top
        val other = if (swap) top else bottom
        val cx = scr.centerX()
        val cy = scr.centerY()
        when (kind) {
            L_SINGLE -> {
                val k = min(scr.width() / pw, scr.height() / ph)
                prom.set(cx - pw * k / 2f, cy - ph * k / 2f, cx + pw * k / 2f, cy + ph * k / 2f)
                other.setEmpty()
            }
            L_LARGE -> {
                val q = 3f
                val totalW = pw + ow / q
                val k = min(scr.width() / totalW, scr.height() / ph)
                val l = cx - totalW * k / 2f
                prom.set(l, cy - ph * k / 2f, l + pw * k, cy + ph * k / 2f)
                other.set(prom.right, prom.bottom - oh * k / q, prom.right + ow * k / q, prom.bottom)
            }
            L_SIDE -> {
                val totalW = pw + ow
                val hh = max(ph, oh)
                val k = min(scr.width() / totalW, scr.height() / hh)
                val l = cx - totalW * k / 2f
                prom.set(l, cy - ph * k / 2f, l + pw * k, cy + ph * k / 2f)
                other.set(prom.right, cy - oh * k / 2f, prom.right + ow * k, cy + oh * k / 2f)
            }
            else -> {
                val gap = 0f
                val k = min(scr.width() / max(pw, ow), scr.height() / (ph + oh + gap))
                val y = cy - (ph + oh) * k / 2f
                prom.set(cx - pw * k / 2f, y, cx + pw * k / 2f, y + ph * k)
                other.set(cx - ow * k / 2f, prom.bottom, cx + ow * k / 2f, prom.bottom + oh * k)
            }
        }
    }

    /** Draws the game on [top] and the menu on [bottom], skipping hidden ones. */
    fun screens(c: Canvas, t: Float, tap: Boolean = true) {
        if (!top.isEmpty) world(c, top, t)
        if (!bottom.isEmpty) {
            touch(c, bottom, t)
            if (tap) touchTap(c, bottom, t)
        }
    }

    /** A fingertip tapping the item slots now and then. */
    fun touchTap(c: Canvas, box: RectF, t: Float) {
        val p = frac(t / 2.4f)
        val on = Ck.window(p, 0.2f, 0.75f, 0.12f)
        if (on <= 0f) return
        val slot = floor(t / 2.4f).toInt() % 4
        val m = box.height() * 0.06f
        val gap = box.width() * 0.035f
        val sw = (box.width() - 2f * m - 3f * gap) / 4f
        val x = box.left + m + slot * (sw + gap) + sw / 2f
        val sh = min(sw, box.height() * 0.28f)
        val y = box.bottom - m - sh / 2f
        val press = Ck.window(p, 0.35f, 0.55f, 0.05f)
        Ck.finger(c, x + box.height() * 0.04f, y + box.height() * 0.06f, max(5f * Ck.d, box.height() * 0.13f) * on, press,
            if (p in 0.38f..0.7f) (p - 0.38f) / 0.32f else -1f)
    }

    /** The black screen of the last [phone]. */
    val phoneScreen = RectF()

    /** A landscape phone centred on (cx, cy), [pw] wide; its screen is left in [phoneScreen]. Returns the save count. */
    fun phone(c: Canvas, cx: Float, cy: Float, pw: Float): Int {
        val ph = pw / 2.05f
        val save = Ck.phoneBegin(c, cx, cy, pw, ph, 0f)
        phoneScreen.set(Ck.screen)
        Ck.fill.color = Ck.BLACK
        c.drawRoundRect(phoneScreen, ph * 0.06f, ph * 0.06f, Ck.fill)
        return save
    }

    /** The widest landscape phone that fits [w] x [h], at most [hk] of the height tall. */
    fun phoneWidth(w: Float, h: Float, hk: Float = 0.78f): Float = min(w * 0.9f, h * hk * 2.05f)

    /**
     * The open 3DS centred on (cx, cy), [s] tall: the lid with the 3D screen and inner camera, the hinge and
     * the base with the touch screen, Circle Pad, D-pad and buttons. [newModel] adds the C-stick and the
     * ZL / ZR buttons of the New 3DS. Leaves the screens in [top] and [bottom].
     */
    fun console(c: Canvas, cx: Float, cy: Float, s: Float, newModel: Boolean = true, a: Float = 1f, body: Int = 0xFF2C3442.toInt()) {
        val k = s / 100f
        val f = Ck.fill
        val st = Ck.stroke
        val w = 90f * k
        val y0 = cy - 50f * k
        // Lid.
        f.color = Ck.alpha(0x40000000, a)
        r.set(cx - w / 2f, y0 + 1.5f * k, cx + w / 2f, y0 + 49f * k + 1.5f * k)
        c.drawRoundRect(r, 6f * k, 6f * k, f)
        r.set(cx - w / 2f, y0, cx + w / 2f, y0 + 49f * k)
        f.color = Ck.alpha(body, a)
        c.drawRoundRect(r, 6f * k, 6f * k, f)
        st.color = Ck.alpha(Ck.BODY_RIM, a)
        st.strokeWidth = 1.3f * Ck.d
        c.drawRoundRect(r, 6f * k, 6f * k, st)
        if (newModel) {
            // ZL / ZR peeking above the lid's hinge edge are on the base; on the lid show nothing extra.
        }
        val tsH = 33f * k
        val tsW = tsH * TOP_W / TOP_H
        top.set(cx - tsW / 2f, y0 + 9f * k, cx + tsW / 2f, y0 + 9f * k + tsH)
        r.set(top.left - 2.2f * k, top.top - 2.2f * k, top.right + 2.2f * k, top.bottom + 2.2f * k)
        f.color = Ck.alpha(0xFF0B1017.toInt(), a)
        c.drawRoundRect(r, 2f * k, 2f * k, f)
        // Inner camera and the 3D depth slider.
        f.color = Ck.alpha(0xFF0B1017.toInt(), a)
        c.drawCircle(cx, y0 + 4.2f * k, 1.4f * k, f)
        f.color = Ck.alpha(0xFF3A5A7A.toInt(), a)
        c.drawCircle(cx, y0 + 4.2f * k, 0.7f * k, f)
        r.set(top.right + 3.3f * k, top.top + 4f * k, top.right + 4.6f * k, top.top + 16f * k)
        f.color = Ck.alpha(0xFF0B1017.toInt(), a)
        c.drawRoundRect(r, k, k, f)
        // Hinge.
        r.set(cx - w * 0.46f, y0 + 49f * k, cx + w * 0.46f, y0 + 52f * k)
        f.color = Ck.alpha(MiniScene.mix(body, 0xFF000000.toInt(), 0.35f), a)
        c.drawRect(r, f)
        // Base.
        val by = y0 + 52f * k
        if (newModel) {
            f.color = Ck.alpha(0xFF1B212B.toInt(), a)
            r.set(cx - w * 0.47f, by - 1.6f * k, cx - w * 0.32f, by + 2f * k)
            c.drawRoundRect(r, k, k, f)
            r.set(cx + w * 0.32f, by - 1.6f * k, cx + w * 0.47f, by + 2f * k)
            c.drawRoundRect(r, k, k, f)
        }
        f.color = Ck.alpha(0x40000000, a)
        r.set(cx - w / 2f, by + 1.5f * k, cx + w / 2f, by + 48f * k + 1.5f * k)
        c.drawRoundRect(r, 6f * k, 6f * k, f)
        r.set(cx - w / 2f, by, cx + w / 2f, by + 48f * k)
        f.color = Ck.alpha(body, a)
        c.drawRoundRect(r, 6f * k, 6f * k, f)
        c.drawRoundRect(r, 6f * k, 6f * k, st)
        val bsH = 29f * k
        val bsW = bsH * BOT_W / BOT_H
        bottom.set(cx - bsW / 2f, by + 4.5f * k, cx + bsW / 2f, by + 4.5f * k + bsH)
        r.set(bottom.left - 1.6f * k, bottom.top - 1.6f * k, bottom.right + 1.6f * k, bottom.bottom + 1.6f * k)
        f.color = Ck.alpha(0xFF0B1017.toInt(), a)
        c.drawRoundRect(r, 1.5f * k, 1.5f * k, f)
        // Circle Pad and D-pad on the left.
        val lx = cx - w * 0.38f
        f.color = Ck.alpha(0xFF1B212B.toInt(), a)
        c.drawCircle(lx, by + 11f * k, 5.6f * k, f)
        f.color = Ck.alpha(0xFF59657A.toInt(), a)
        c.drawCircle(lx, by + 11f * k, 4.2f * k, f)
        Ck.dpad(c, lx, by + 27f * k, 4.6f * k, a * 0.95f)
        // Face buttons, and the C-stick nub above them on the New 3DS.
        val rx = cx + w * 0.38f
        val g = 4.4f * k
        for (i in 0 until 4) {
            f.color = Ck.alpha(Ck.GLYPH[i], 0.85f * a)
            c.drawCircle(Ck.faceX(i, rx, g), Ck.faceY(i, by + 14f * k, g), 2.1f * k, f)
        }
        if (newModel) {
            f.color = Ck.alpha(0xFF0F141B.toInt(), a)
            c.drawCircle(rx - 6.4f * k, by + 5f * k, 1.6f * k, f)
            f.color = Ck.alpha(0xFF7A879C.toInt(), a)
            c.drawCircle(rx - 6.4f * k, by + 5f * k, 0.9f * k, f)
        }
        // Start / select / home under the touch screen, and the microphone hole.
        f.color = Ck.alpha(0xFF1B212B.toInt(), a)
        for (i in -1..1) {
            r.set(cx + i * 9f * k - 3f * k, by + 38f * k, cx + i * 9f * k + 3f * k, by + 40f * k)
            c.drawRoundRect(r, k, k, f)
        }
        c.drawCircle(cx + w * 0.2f, by + 43.5f * k, 0.8f * k, f)
        // Power LED.
        f.color = Ck.alpha(0xFF5FE08E.toInt(), a)
        c.drawCircle(rx + 2f * k, by + 40f * k, 0.9f * k, f)
    }

    /** Where the 3DS microphone sits on the last [console] of height [s] centred on (cx, cy). */
    fun micX(cx: Float, s: Float) = cx + s * 0.9f * 0.2f
    fun micY(cy: Float, s: Float) = cy + s * 0.02f + s * 0.435f

    // ---------------------------------------------------------------------------------------------
    // Shared parts for the system and input previews.
    // ---------------------------------------------------------------------------------------------

    /** A game card with a region code on its label. */
    fun cartridge(c: Canvas, cx: Float, cy: Float, s: Float, region: String, color: Int, a: Float = 1f) {
        val f = Ck.fill
        val w = s * 0.86f
        p.reset()
        p.moveTo(cx - w / 2f, cy - s / 2f)
        p.lineTo(cx + w / 2f - s * 0.14f, cy - s / 2f)
        p.lineTo(cx + w / 2f, cy - s / 2f + s * 0.14f)
        p.lineTo(cx + w / 2f, cy + s / 2f)
        p.lineTo(cx - w / 2f, cy + s / 2f)
        p.close()
        f.color = Ck.alpha(0xFF3A4352.toInt(), a)
        c.drawPath(p, f)
        Ck.stroke.color = Ck.alpha(Ck.BODY_RIM, a)
        Ck.stroke.strokeWidth = 1.2f * Ck.d
        c.drawPath(p, Ck.stroke)
        r.set(cx - w * 0.38f, cy - s * 0.32f, cx + w * 0.38f, cy + s * 0.18f)
        f.color = Ck.alpha(color, 0.9f * a)
        c.drawRoundRect(r, s * 0.05f, s * 0.05f, f)
        Ck.label(c, region, cx, r.centerY(), s * 0.2f, Ck.alpha(0xFF0B1118.toInt(), a))
        f.color = Ck.alpha(0xFFB99A4E.toInt(), a)
        for (i in 0 until 5) {
            val x = cx - w * 0.32f + i * w * 0.16f
            c.drawRect(x, cy + s * 0.32f, x + w * 0.08f, cy + s * 0.46f, f)
        }
    }

    /** An SD card. */
    fun sdCard(c: Canvas, cx: Float, cy: Float, s: Float, color: Int, a: Float = 1f) {
        val w = s * 0.76f
        p.reset()
        p.moveTo(cx - w / 2f, cy - s / 2f)
        p.lineTo(cx + w / 2f - s * 0.2f, cy - s / 2f)
        p.lineTo(cx + w / 2f, cy - s / 2f + s * 0.2f)
        p.lineTo(cx + w / 2f, cy + s / 2f)
        p.lineTo(cx - w / 2f, cy + s / 2f)
        p.close()
        Ck.fill.color = Ck.alpha(0xFF283444.toInt(), a)
        c.drawPath(p, Ck.fill)
        Ck.stroke.color = Ck.alpha(color, a)
        Ck.stroke.strokeWidth = 1.6f * Ck.d
        c.drawPath(p, Ck.stroke)
        Ck.fill.color = Ck.alpha(0xFFB99A4E.toInt(), a)
        for (i in 0 until 4) {
            val x = cx - w * 0.34f + i * w * 0.17f
            c.drawRect(x, cy - s * 0.42f, x + w * 0.09f, cy - s * 0.22f, Ck.fill)
        }
        r.set(cx - w * 0.32f, cy - s * 0.08f, cx + w * 0.32f, cy + s * 0.36f)
        Ck.fill.color = Ck.alpha(color, 0.75f * a)
        c.drawRoundRect(r, s * 0.04f, s * 0.04f, Ck.fill)
    }

    /** A small server box (a PC running the input server), with blinking lights. */
    fun server(c: Canvas, cx: Float, cy: Float, s: Float, t: Float, color: Int = Ck.TEAL) {
        val f = Ck.fill
        for (i in 0 until 3) {
            val y = cy - s * 0.5f + i * s * 0.36f
            r.set(cx - s * 0.5f, y, cx + s * 0.5f, y + s * 0.3f)
            f.color = 0xFF263142.toInt()
            c.drawRoundRect(r, s * 0.06f, s * 0.06f, f)
            Ck.stroke.color = Ck.BODY_RIM
            Ck.stroke.strokeWidth = Ck.d
            c.drawRoundRect(r, s * 0.06f, s * 0.06f, Ck.stroke)
            val on = frac(t * 1.7f + i * 0.37f) < 0.6f
            f.color = if (on) color else Ck.alpha(color, 0.25f)
            c.drawCircle(cx - s * 0.33f, y + s * 0.15f, s * 0.045f, f)
            f.color = 0x33FFFFFF
            c.drawRect(cx - s * 0.18f, y + s * 0.12f, cx + s * 0.36f, y + s * 0.18f, f)
        }
    }

    /** Wi-Fi style arcs radiating from (x, y) towards the top; [k] 0..1 lights them in turn. */
    fun waves(c: Canvas, x: Float, y: Float, s: Float, t: Float, color: Int, a: Float = 1f) {
        Ck.stroke.strokeWidth = max(1.4f * Ck.d, s * 0.12f)
        for (i in 0 until 3) {
            val lit = 0.35f + 0.65f * Ck.window(frac(t * 1.2f - i * 0.18f), 0f, 0.5f, 0.15f)
            Ck.stroke.color = Ck.alpha(color, lit * a)
            val rr = s * (0.35f + i * 0.32f)
            r.set(x - rr, y - rr, x + rr, y + rr)
            c.drawArc(r, -135f, 90f, false, Ck.stroke)
        }
        Ck.fill.color = Ck.alpha(color, a)
        c.drawCircle(x, y, s * 0.1f, Ck.fill)
    }

    /** A dot travelling from (x1, y1) to (x2, y2): a packet, [p] 0..1 along the way. */
    fun packet(c: Canvas, x1: Float, y1: Float, x2: Float, y2: Float, p: Float, s: Float, color: Int) {
        if (p < 0f || p > 1f) return
        val a = Ck.window(p, 0f, 1f, 0.15f)
        val x = x1 + (x2 - x1) * p
        val y = y1 + (y2 - y1) * p
        Ck.glow(c, x, y, s, color, a)
        Ck.fill.color = Ck.alpha(color, a)
        r.set(x - s, y - s * 0.7f, x + s, y + s * 0.7f)
        c.drawRoundRect(r, s * 0.35f, s * 0.35f, Ck.fill)
    }

    /** A dashed link line between two points. */
    fun link(c: Canvas, x1: Float, y1: Float, x2: Float, y2: Float, color: Int) {
        Ck.stroke.color = color
        Ck.stroke.strokeWidth = 1.6f * Ck.d
        Ck.stroke.pathEffect = Ck.dashed()
        c.drawLine(x1, y1, x2, y2, Ck.stroke)
        Ck.stroke.pathEffect = null
    }

    /**
     * A waveform in a card from [l] to [rr], centred on [cy]: [amp] is its height share, [wave] its
     * wavelength in card widths, [scroll] moves it; [gap] (0..1) cuts silent holes into it.
     */
    fun waveform(
        c: Canvas, l: Float, cy: Float, rr: Float, hh: Float, t: Float, amp: Float, wave: Float, color: Int,
        gaps: Boolean = false, noise: Boolean = false, scroll: Float = 1f
    ) {
        Ck.card(c, l, cy - hh, rr, cy + hh, hh * 0.25f)
        val w = rr - l
        val ml = l + hh * 0.2f
        val mr = rr - hh * 0.2f
        Ck.stroke.color = 0x22FFFFFF
        Ck.stroke.strokeWidth = Ck.d
        c.drawLine(ml, cy, mr, cy, Ck.stroke)
        p.reset()
        val n = 90
        var started = false
        for (i in 0..n) {
            val u = i / n.toFloat()
            val x = ml + (mr - ml) * u
            val ph = u + t * 0.35f * scroll
            var a = amp * (0.75f + 0.25f * sin(ph * 6.2832f * 0.9f))
            if (gaps) {
                val g = frac(ph * 1.6f)
                if (g > 0.62f && g < 0.82f) a = 0f
            }
            val v = if (noise) (hash(i + floor(t * 14f).toInt() * 97) * 2f - 1f) * amp
            else sin(ph * 6.2832f / max(0.01f, wave) * (w / (mr - ml))) * a
            val y = cy - v * hh * 0.8f
            if (!started) { p.moveTo(x, y); started = true } else p.lineTo(x, y)
        }
        Ck.stroke.color = Ck.alpha(color, 0.25f)
        Ck.stroke.strokeWidth = 4f * Ck.d
        c.drawPath(p, Ck.stroke)
        Ck.stroke.color = color
        Ck.stroke.strokeWidth = 1.8f * Ck.d
        c.drawPath(p, Ck.stroke)
        if (gaps) {
            // Clicks at the edges of each hole.
            for (i in 0..n step 3) {
                val u = i / n.toFloat()
                val g = frac((u + t * 0.35f * scroll) * 1.6f)
                if (abs(g - 0.62f) < 0.02f || abs(g - 0.82f) < 0.02f) {
                    val x = ml + (mr - ml) * u
                    Ck.stroke.color = Ck.RED
                    Ck.stroke.strokeWidth = 1.6f * Ck.d
                    c.drawLine(x, cy - hh * 0.75f, x, cy + hh * 0.75f, Ck.stroke)
                }
            }
        }
    }

    /** A speaker with sound arcs; [level] 0..1 sets how many arcs and how bright. */
    fun speaker(c: Canvas, x: Float, y: Float, s: Float, level: Float, t: Float, color: Int = Ck.INK) {
        val f = Ck.fill
        p.reset()
        p.moveTo(x - s * 0.5f, y - s * 0.22f)
        p.lineTo(x - s * 0.22f, y - s * 0.22f)
        p.lineTo(x + s * 0.12f, y - s * 0.5f)
        p.lineTo(x + s * 0.12f, y + s * 0.5f)
        p.lineTo(x - s * 0.22f, y + s * 0.22f)
        p.lineTo(x - s * 0.5f, y + s * 0.22f)
        p.close()
        f.color = color
        c.drawPath(p, f)
        Ck.stroke.strokeWidth = max(1.4f * Ck.d, s * 0.09f)
        for (i in 0 until 3) {
            val on = level * 3f - i
            if (on <= 0f) break
            val pulse = 0.6f + 0.4f * Ck.window(frac(t * 1.6f - i * 0.22f), 0f, 0.6f, 0.2f)
            Ck.stroke.color = Ck.alpha(Ck.TEAL, on.coerceAtMost(1f) * pulse)
            val rr = s * (0.42f + i * 0.28f)
            r.set(x + s * 0.12f - rr, y - rr, x + s * 0.12f + rr, y + rr)
            c.drawArc(r, -40f, 80f, false, Ck.stroke)
        }
    }

    /** A microphone. */
    fun mic(c: Canvas, x: Float, y: Float, s: Float, color: Int) {
        r.set(x - s * 0.22f, y - s * 0.5f, x + s * 0.22f, y + s * 0.12f)
        Ck.fill.color = color
        c.drawRoundRect(r, s * 0.22f, s * 0.22f, Ck.fill)
        Ck.stroke.color = color
        Ck.stroke.strokeWidth = max(1.3f * Ck.d, s * 0.08f)
        r.set(x - s * 0.36f, y - s * 0.3f, x + s * 0.36f, y + s * 0.3f)
        c.drawArc(r, 0f, 180f, false, Ck.stroke)
        c.drawLine(x, y + s * 0.3f, x, y + s * 0.48f, Ck.stroke)
        c.drawLine(x - s * 0.2f, y + s * 0.48f, x + s * 0.2f, y + s * 0.48f, Ck.stroke)
    }

    /** A folder. */
    fun folder(c: Canvas, x: Float, y: Float, s: Float, color: Int, open: Float = 0f) {
        val f = Ck.fill
        r.set(x - s * 0.5f, y - s * 0.36f, x - s * 0.08f, y - s * 0.2f)
        f.color = MiniScene.mix(color, 0xFF000000.toInt(), 0.25f)
        c.drawRoundRect(r, s * 0.05f, s * 0.05f, f)
        r.set(x - s * 0.5f, y - s * 0.28f, x + s * 0.5f, y + s * 0.36f)
        c.drawRoundRect(r, s * 0.06f, s * 0.06f, f)
        f.color = color
        r.set(x - s * 0.5f, y - s * 0.16f + open * s * 0.1f, x + s * 0.5f, y + s * 0.36f)
        c.drawRoundRect(r, s * 0.06f, s * 0.06f, f)
    }

    /** A texture tile: a small brick pattern. */
    fun tile(c: Canvas, x: Float, y: Float, s: Float, seed: Int, a: Float = 1f) {
        val f = Ck.fill
        r.set(x - s / 2f, y - s / 2f, x + s / 2f, y + s / 2f)
        f.color = Ck.alpha(TILE_COLORS[seed % TILE_COLORS.size], a)
        c.drawRect(r, f)
        f.color = Ck.alpha(0x40000000, a)
        val q = s / 4f
        for (i in 1 until 4) c.drawRect(x - s / 2f, y - s / 2f + i * q - 0.6f, x + s / 2f, y - s / 2f + i * q + 0.6f, f)
        for (row in 0 until 4) {
            val off = if (row % 2 == 0) 0f else q
            var xx = x - s / 2f + off + q
            while (xx < x + s / 2f) {
                c.drawRect(xx - 0.6f, y - s / 2f + row * q, xx + 0.6f, y - s / 2f + (row + 1) * q, f)
                xx += 2f * q
            }
        }
        Ck.stroke.color = Ck.alpha(0x60FFFFFF, a)
        Ck.stroke.strokeWidth = Ck.d
        c.drawRect(r, Ck.stroke)
    }

    private val TILE_COLORS = intArrayOf(0xFFB0704A.toInt(), 0xFF4B9258.toInt(), 0xFFCBA672.toInt(), 0xFF5D8FB8.toInt())

    /** A viewfinder: four corner brackets inside [box]. */
    fun viewfinder(c: Canvas, box: RectF, color: Int) {
        val l = box.height() * 0.16f
        val m = box.height() * 0.08f
        Ck.stroke.color = color
        Ck.stroke.strokeWidth = max(1.4f * Ck.d, box.height() * 0.025f)
        val x0 = box.left + m
        val y0 = box.top + m
        val x1 = box.right - m
        val y1 = box.bottom - m
        c.drawLine(x0, y0, x0 + l, y0, Ck.stroke); c.drawLine(x0, y0, x0, y0 + l, Ck.stroke)
        c.drawLine(x1, y0, x1 - l, y0, Ck.stroke); c.drawLine(x1, y0, x1, y0 + l, Ck.stroke)
        c.drawLine(x0, y1, x0 + l, y1, Ck.stroke); c.drawLine(x0, y1, x0, y1 - l, Ck.stroke)
        c.drawLine(x1, y1, x1 - l, y1, Ck.stroke); c.drawLine(x1, y1, x1, y1 - l, Ck.stroke)
    }

    /**
     * A photo for the camera previews: mountains under a sun on the left and a signpost arrow pointing
     * right, so a mirrored picture is easy to spot.
     */
    fun photo(c: Canvas, box: RectF) {
        val f = Ck.fill
        val w = box.width()
        val h = box.height()
        c.save()
        c.clipRect(box)
        f.color = 0xFF6FA6D2.toInt()
        c.drawRect(box, f)
        f.color = 0xFFF6D27E.toInt()
        c.drawCircle(box.left + w * 0.22f, box.top + h * 0.26f, h * 0.12f, f)
        p.reset()
        p.moveTo(box.left, box.top + h * 0.75f)
        p.lineTo(box.left + w * 0.3f, box.top + h * 0.38f)
        p.lineTo(box.left + w * 0.5f, box.top + h * 0.6f)
        p.lineTo(box.left + w * 0.66f, box.top + h * 0.46f)
        p.lineTo(box.right, box.top + h * 0.78f)
        p.lineTo(box.right, box.bottom)
        p.lineTo(box.left, box.bottom)
        p.close()
        f.color = 0xFF4F7D63.toInt()
        c.drawPath(p, f)
        p.reset()
        p.moveTo(box.left + w * 0.3f, box.top + h * 0.38f)
        p.lineTo(box.left + w * 0.36f, box.top + h * 0.45f)
        p.lineTo(box.left + w * 0.24f, box.top + h * 0.45f)
        p.close()
        f.color = 0xFFF2F4F6.toInt()
        c.drawPath(p, f)
        // The signpost pointing right.
        f.color = TRUNK
        c.drawRect(box.left + w * 0.7f, box.top + h * 0.5f, box.left + w * 0.73f, box.bottom - h * 0.06f, f)
        p.reset()
        p.moveTo(box.left + w * 0.62f, box.top + h * 0.42f)
        p.lineTo(box.left + w * 0.84f, box.top + h * 0.42f)
        p.lineTo(box.left + w * 0.92f, box.top + h * 0.5f)
        p.lineTo(box.left + w * 0.84f, box.top + h * 0.58f)
        p.lineTo(box.left + w * 0.62f, box.top + h * 0.58f)
        p.close()
        f.color = Ck.AMBER
        c.drawPath(p, f)
        c.restore()
    }

    /** A small tag in a dark pill, in the given corner of [box] ([right] / [low]). */
    fun cornerTag(c: Canvas, box: RectF, s: String, color: Int, right: Boolean, low: Boolean = false, size: Float = 0f) {
        val ts = if (size > 0f) size else max(8f * Ck.d, box.height() * 0.1f)
        Ck.text.textSize = ts
        val tw = Ck.text.measureText(s)
        val m = ts * 0.5f
        val x = if (right) box.right - m - tw / 2f - ts * 0.55f else box.left + m + tw / 2f + ts * 0.55f
        val y = if (low) box.bottom - m - ts * 0.75f else box.top + m + ts * 0.75f
        Ck.tag(c, s, x, y, ts, color)
    }

    /** A perspective floor or wall: [tex] mapped onto the quad (x0..x3, y0..y3) with or without filtering. */
    private val polyMatrix = Matrix()
    private val polySrc = FloatArray(8)
    private val polyDst = FloatArray(8)
    private val texPaint = Paint(Paint.ANTI_ALIAS_FLAG)
    fun texturedQuad(c: Canvas, tex: Bitmap, quad: FloatArray, repeat: Float, filtered: Boolean) {
        val bw = tex.width * repeat
        val bh = tex.height * repeat
        polySrc[0] = 0f; polySrc[1] = 0f
        polySrc[2] = bw; polySrc[3] = 0f
        polySrc[4] = bw; polySrc[5] = bh
        polySrc[6] = 0f; polySrc[7] = bh
        for (i in 0 until 8) polyDst[i] = quad[i]
        polyMatrix.setPolyToPoly(polySrc, 0, polyDst, 0, 4)
        c.save()
        c.concat(polyMatrix)
        texPaint.shader = BitmapShader(tex, Shader.TileMode.REPEAT, Shader.TileMode.REPEAT)
        texPaint.isFilterBitmap = filtered
        c.drawRect(0f, 0f, bw, bh, texPaint)
        texPaint.shader = null
        c.restore()
    }

    /** Draws [n] squares in a row, the first [lit] of them filled: cores, slots, frames. */
    fun cells(c: Canvas, l: Float, cy: Float, s: Float, n: Int, lit: Int, color: Int, gap: Float = s * 0.3f) {
        for (i in 0 until n) {
            r.set(l + i * (s + gap), cy - s / 2f, l + i * (s + gap) + s, cy + s / 2f)
            Ck.fill.color = if (i < lit) color else 0x22FFFFFF
            c.drawRoundRect(r, s * 0.2f, s * 0.2f, Ck.fill)
        }
    }
}
