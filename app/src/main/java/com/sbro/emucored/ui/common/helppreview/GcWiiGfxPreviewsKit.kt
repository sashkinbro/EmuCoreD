// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.Shader
import com.sbro.emucored.ui.common.helppreview.EmuKit.AMBER
import com.sbro.emucored.ui.common.helppreview.EmuKit.CORAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.GREEN
import com.sbro.emucored.ui.common.helppreview.EmuKit.INK
import com.sbro.emucored.ui.common.helppreview.EmuKit.TEAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.alpha
import com.sbro.emucored.ui.common.helppreview.EmuKit.fill
import com.sbro.emucored.ui.common.helppreview.EmuKit.rect
import com.sbro.emucored.ui.common.helppreview.EmuKit.stroke
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin

/*
 * Shared pieces for the ECD (GameCube / Wii) graphics previews: a small GameCube-era 3D adventure world
 * drawn in code (GcWorld), frame-time graphs, pipeline nodes (EFB, XFB, RAM, TV) with flowing data, CPU/GPU
 * lanes, a magnifying loupe and the high-resolution texture used by the texture-pack options.
 * Sizes are given in `u`, a hundredth of the picture height.
 */

internal object Dg {
    fun u(h: Float) = h / 100f

    fun frac(v: Float) = v - floor(v)

    fun smooth(a: Float, b: Float, x: Float) = MiniScene.smooth(a, b, x)

    /** 0 → 1 → 0 over [a]..[b] rising and [c]..[d] falling. */
    fun window(x: Float, a: Float, b: Float, c: Float, d: Float) = smooth(a, b, x) * (1f - smooth(c, d, x))

    /** Rounded rectangle fill. */
    fun rr(c: Canvas, l: Float, t: Float, r: Float, b: Float, rad: Float, color: Int) {
        rect.set(l, t, r, b)
        fill.style = Paint.Style.FILL
        fill.color = color
        c.drawRoundRect(rect, rad, rad, fill)
    }

    /** Rounded rectangle outline. */
    fun rrs(c: Canvas, l: Float, t: Float, r: Float, b: Float, rad: Float, color: Int, width: Float) {
        rect.set(l, t, r, b)
        stroke.color = color
        stroke.strokeWidth = width
        c.drawRoundRect(rect, rad, rad, stroke)
    }

    /** A dashed rectangle outline; [phase] marches the dashes. */
    fun dashedRect(c: Canvas, l: Float, t: Float, r: Float, b: Float, color: Int, width: Float, dash: Float, phase: Float) {
        stroke.color = color
        stroke.strokeWidth = width
        stroke.strokeCap = Paint.Cap.BUTT
        dashLine(c, l, t, r, t, dash, phase)
        dashLine(c, r, t, r, b, dash, phase)
        dashLine(c, r, b, l, b, dash, phase)
        dashLine(c, l, b, l, t, dash, phase)
        stroke.strokeCap = Paint.Cap.ROUND
    }

    /** A dashed line with the current [stroke] settings. */
    fun dashLine(c: Canvas, x0: Float, y0: Float, x1: Float, y1: Float, dash: Float, phase: Float = 0f) {
        val len = kotlin.math.sqrt((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0))
        if (len < 0.5f) return
        val dx = (x1 - x0) / len
        val dy = (y1 - y0) / len
        var s = -frac(phase) * dash * 2f
        while (s < len) {
            val a = max(0f, s)
            val b = min(len, s + dash)
            if (b > a) c.drawLine(x0 + dx * a, y0 + dy * a, x0 + dx * b, y0 + dy * b, stroke)
            s += dash * 2f
        }
    }

    /**
     * A data link from (x0,y0) to (x1,y1): a faint track, an arrow head and packets travelling along it.
     * [speed] is trips per second; [active] 0 draws only a dim dashed track.
     */
    fun link(c: Canvas, x0: Float, y0: Float, x1: Float, y1: Float, t: Float, color: Int, u: Float, speed: Float, active: Float = 1f, packets: Int = 3) {
        val a = active.coerceIn(0f, 1f)
        if (a < 0.02f) {
            stroke.color = 0x30FFFFFF
            stroke.strokeWidth = u * 0.7f
            dashLine(c, x0, y0, x1, y1, u * 2f)
            return
        }
        stroke.color = alpha(color, 0.28f * a)
        stroke.strokeWidth = u * 1.6f
        c.drawLine(x0, y0, x1, y1, stroke)
        val ang = kotlin.math.atan2(y1 - y0, x1 - x0)
        val hl = u * 3.2f
        stroke.color = alpha(color, 0.9f * a)
        stroke.strokeWidth = u * 1.2f
        c.drawLine(x1, y1, x1 - cos(ang - 0.6f) * hl, y1 - sin(ang - 0.6f) * hl, stroke)
        c.drawLine(x1, y1, x1 - cos(ang + 0.6f) * hl, y1 - sin(ang + 0.6f) * hl, stroke)
        for (i in 0 until packets) {
            val k = frac(t * speed + i / packets.toFloat())
            val px = x0 + (x1 - x0) * k
            val py = y0 + (y1 - y0) * k
            val fade = smooth(0f, 0.12f, k) * (1f - smooth(0.85f, 1f, k)) * a
            fill.style = Paint.Style.FILL
            fill.color = alpha(color, 0.22f * fade)
            c.drawCircle(px, py, u * 3f, fill)
            fill.color = alpha(color, fade)
            rect.set(px - u * 1.5f, py - u * 1.5f, px + u * 1.5f, py + u * 1.5f)
            c.drawRoundRect(rect, u * 0.5f, u * 0.5f, fill)
        }
    }

    /** A titled node card: dark glass with a coloured title token (EFB, RAM...) in its top-left corner. */
    fun node(c: Canvas, l: Float, t: Float, r: Float, b: Float, title: String, color: Int, u: Float, lit: Float = 1f) {
        val k = lit.coerceIn(0f, 1f)
        rr(c, l, t, r, b, u * 3f, 0xE60B121B.toInt())
        rrs(c, l, t, r, b, u * 3f, alpha(color, 0.25f + 0.6f * k), u * 0.8f)
        val size = u * 8.5f
        EmuKit.text.textSize = size
        val tw = EmuKit.text.measureText(title)
        rr(c, l + u * 2f, t + u * 2f, l + u * 5f + tw, t + u * 2.5f + size * 1.25f, u * 2f, alpha(color, 0.18f + 0.2f * k))
        EmuKit.label(c, title, l + u * 3.5f, t + u * 2.25f + size * 0.62f, size, alpha(color, 0.45f + 0.55f * k), Paint.Align.LEFT)
    }

    /** Height a [node] title takes, so contents start below it. */
    fun nodeHeader(u: Float) = u * 2.5f + u * 8.5f * 1.25f + u * 1.5f

    /** A memory stick: green board, black chips and gold contacts. */
    fun ram(c: Canvas, cx: Float, cy: Float, s: Float, lit: Float = 1f) {
        val hw = s * 0.75f
        val hh = s * 0.28f
        val k = lit.coerceIn(0f, 1f)
        rr(c, cx - hw, cy - hh, cx + hw, cy + hh, s * 0.05f, EmuKit.mix(0xFF2B3440.toInt(), 0xFF2E7D4F.toInt(), k))
        for (i in 0 until 4) {
            val x = cx - hw * 0.82f + i * hw * 0.44f
            rr(c, x, cy - hh * 0.62f, x + hw * 0.32f, cy + hh * 0.35f, s * 0.02f, 0xFF12161C.toInt())
        }
        fill.color = EmuKit.mix(0xFF4A5260.toInt(), 0xFFE0B24A.toInt(), k)
        var x = cx - hw * 0.9f
        while (x < cx + hw * 0.88f) {
            c.drawRect(x, cy + hh * 0.55f, x + s * 0.035f, cy + hh, fill)
            x += s * 0.07f
        }
    }

    /** A small television with [content] drawn into its screen. */
    fun tv(c: Canvas, l: Float, t: Float, r: Float, b: Float, u: Float, content: (Canvas, Float, Float, Float, Float) -> Unit) {
        rr(c, l, t, r, b, u * 3f, 0xFF1A2230.toInt())
        rrs(c, l, t, r, b, u * 3f, 0x40FFFFFF, u * 0.6f)
        val il = l + u * 2.2f
        val it = t + u * 2.2f
        val ir = r - u * 2.2f
        val ib = b - u * 4.5f
        c.save()
        rect.set(il, it, ir, ib)
        clipRound(c, il, it, ir, ib, u * 1.6f)
        content(c, il, it, ir, ib)
        c.restore()
        fill.color = GREEN
        c.drawCircle(r - u * 4f, b - u * 2.3f, u * 0.9f, fill)
        // Stand.
        rr(c, (l + r) / 2f - u * 6f, b, (l + r) / 2f + u * 6f, b + u * 1.6f, u * 0.8f, 0xFF2A3446.toInt())
    }

    private val clipPath = Path()

    fun clipRound(c: Canvas, l: Float, t: Float, r: Float, b: Float, rad: Float) {
        clipPath.reset()
        rect.set(l, t, r, b)
        clipPath.addRoundRect(rect, rad, rad, Path.Direction.CW)
        c.clipPath(clipPath)
    }

    /** An hourglass: the CPU waiting for the GPU. [turn] tips it over. */
    fun hourglass(c: Canvas, cx: Float, cy: Float, s: Float, color: Int, turn: Float) {
        c.save()
        c.rotate(turn * 180f, cx, cy)
        val p = EmuKit.path
        p.reset()
        p.moveTo(cx - s * 0.36f, cy - s * 0.5f)
        p.lineTo(cx + s * 0.36f, cy - s * 0.5f)
        p.lineTo(cx, cy)
        p.lineTo(cx + s * 0.36f, cy + s * 0.5f)
        p.lineTo(cx - s * 0.36f, cy + s * 0.5f)
        p.lineTo(cx, cy)
        p.close()
        fill.style = Paint.Style.FILL
        fill.color = alpha(color, 0.3f)
        c.drawPath(p, fill)
        stroke.color = color
        stroke.strokeWidth = s * 0.1f
        c.drawPath(p, stroke)
        c.drawLine(cx - s * 0.45f, cy - s * 0.5f, cx + s * 0.45f, cy - s * 0.5f, stroke)
        c.drawLine(cx - s * 0.45f, cy + s * 0.5f, cx + s * 0.45f, cy + s * 0.5f, stroke)
        c.restore()
    }

    /** A labelled horizontal meter: token on the left, bar, value on the right. */
    fun meter(c: Canvas, l: Float, cy: Float, r: Float, u: Float, tag: String, value: Float, color: Int) {
        val size = u * 7.5f
        EmuKit.label(c, tag, l, cy, size, alpha(INK, 0.75f), Paint.Align.LEFT)
        EmuKit.text.textSize = size
        val tagW = u * 15f
        val valueW = u * 15f
        val bl = l + tagW
        val br = r - valueW
        val bh = u * 3.2f
        rr(c, bl, cy - bh / 2f, br, cy + bh / 2f, bh / 2f, 0x26FFFFFF)
        rr(c, bl, cy - bh / 2f, bl + (br - bl) * value.coerceIn(0.03f, 1f), cy + bh / 2f, bh / 2f, color)
        EmuKit.label(c, percent(value), r, cy, size, color, Paint.Align.RIGHT)
    }

    private val percents = arrayOfNulls<String>(101)

    fun percent(v: Float): String {
        val k = (v * 100f).toInt().coerceIn(0, 100)
        return percents[k] ?: "$k%".also { percents[k] = it }
    }

    /** Draws [b] into the rectangle, optionally mirrored left-right, with [paint]. */
    fun bitmap(c: Canvas, b: Bitmap, l: Float, t: Float, r: Float, bt: Float, paint: Paint, mirror: Boolean = false) {
        GfxKit.src.set(0, 0, b.width, b.height)
        if (mirror) {
            c.save()
            c.scale(-1f, 1f, (l + r) / 2f, 0f)
        }
        GfxKit.dst.set(l, t, r, bt)
        c.drawBitmap(b, GfxKit.src, GfxKit.dst, paint)
        if (mirror) c.restore()
    }

    /**
     * A round loupe at (lx, ly) magnifying [zoom]× whatever [content] draws (in panel coordinates). The ring
     * is teal on the "after" side and light on the "before" side.
     */
    inline fun loupe(c: Canvas, lx: Float, ly: Float, lr: Float, zoom: Float, d: Float, after: Boolean, content: (Canvas) -> Unit) {
        c.save()
        GfxKit.path.reset()
        GfxKit.path.addCircle(lx, ly, lr, Path.Direction.CW)
        c.clipPath(GfxKit.path)
        c.translate(lx, ly)
        c.scale(zoom, zoom)
        c.translate(-lx, -ly)
        content(c)
        c.restore()
        GfxKit.stroke.color = 0x66000000
        GfxKit.stroke.strokeWidth = 5f * d
        c.drawCircle(lx, ly, lr, GfxKit.stroke)
        GfxKit.stroke.color = if (after) GfxKit.TEAL else 0xFFE9EEF4.toInt()
        GfxKit.stroke.strokeWidth = 2f * d
        c.drawCircle(lx, ly, lr, GfxKit.stroke)
    }

    /** A badge plate under the side label of a split picture (left or right), returning its centre x. */
    fun cornerBadge(c: Canvas, w: Float, d: Float, after: Boolean, hw: Float, hh: Float): Float {
        val cx = GfxKit.badgeX(after, w, hw, d)
        GfxIcons.plate(c, cx, badgeY(d, hh), hw, hh, d)
        return cx
    }

    /** Centre y of a [cornerBadge]. */
    fun badgeY(d: Float, hh: Float) = GfxKit.badgeTop(d) + hh

    /** A small token text centred at (cx, cy). */
    fun token(c: Canvas, s: String, cx: Float, cy: Float, size: Float, color: Int) =
        EmuKit.label(c, s, cx, cy, size, color)
}

/** Frame time in milliseconds at a moment, for [FrameGraph]. */
internal fun interface FrameTimes {
    fun ms(time: Float): Float
}

/**
 * A scrolling frame-time graph: a dashed 16.7 ms line, the curve of the last [window] seconds and a soft fill.
 * Hitches above 30 ms turn coral. Drawn into a dark card at (l, t, r, b).
 */
internal object FrameGraph {
    private val line = Path()
    private val area = Path()

    fun draw(c: Canvas, l: Float, t: Float, r: Float, b: Float, time: Float, u: Float, source: FrameTimes, window: Float = 3f, card: Boolean = true) {
        if (card) {
            Dg.rr(c, l, t, r, b, u * 2.5f, 0xCC0B121B.toInt())
            Dg.rrs(c, l, t, r, b, u * 2.5f, 0x26FFFFFF, u * 0.5f)
        }
        val il = l + u * 2.5f
        val ir = r - u * 2.5f
        val it = t + u * 2.5f
        val ib = b - u * 2.5f
        val top = 70f
        fun y(ms: Float) = ib - (ib - it) * (min(ms, top) / top)
        stroke.color = 0x40FFFFFF
        stroke.strokeWidth = u * 0.5f
        stroke.strokeCap = Paint.Cap.BUTT
        Dg.dashLine(c, il, y(16.7f), ir, y(16.7f), u * 1.5f)
        stroke.strokeCap = Paint.Cap.ROUND
        val n = 72
        line.reset()
        area.reset()
        area.moveTo(il, ib)
        var peak = 0f
        for (i in 0..n) {
            val k = i / n.toFloat()
            val ms = source.ms(time - window * (1f - k))
            peak = max(peak, ms)
            val x = il + (ir - il) * k
            val yy = y(ms)
            if (i == 0) line.moveTo(x, yy) else line.lineTo(x, yy)
            area.lineTo(x, yy)
        }
        area.lineTo(ir, ib)
        area.close()
        val hitch = peak > 30f
        fill.style = Paint.Style.FILL
        fill.color = alpha(if (hitch) CORAL else TEAL, 0.16f)
        c.drawPath(area, fill)
        stroke.color = TEAL
        stroke.strokeWidth = u * 1.1f
        c.drawPath(line, stroke)
        if (hitch) {
            // Recolour the parts of the curve above 30 ms.
            c.save()
            c.clipRect(il, it - u * 2f, ir, y(30f))
            stroke.color = CORAL
            c.drawPath(line, stroke)
            c.restore()
        }
    }
}

/**
 * Lanes of work across time, scrolling left: CPU or GPU threads with blocks per frame. One pattern repeats
 * every [period] display refreshes; the dashed lines are refresh deadlines, and work that runs past a frame's
 * deadline (one refresh after it starts) is drawn coral.
 */
internal object Lanes {
    const val WORK = 0
    const val WAIT = 1
    const val COPY = 2
    const val ALT = 3

    var u = 0f
    var l = 0f
    var r = 0f
    var top = 0f
    var laneH = 0f
    var gap = 0f
    var vs = 0f

    /** A token written inside ALT blocks (such as the graphics API they feed), or null. */
    var altTag: String? = null

    fun setup(w: Float, h: Float, lanes: Int) {
        u = h / 100f
        l = w * 0.16f
        r = w * 0.97f
        laneH = if (lanes == 1) h * 0.22f else h * 0.19f
        gap = h * 0.06f
        top = if (lanes == 1) h * 0.44f else h * 0.34f
        vs = w * 0.34f
    }

    fun laneTop(i: Int) = top + i * (laneH + gap)

    /**
     * [pattern] holds (lane, from, to, kind) quadruples in refresh units from the frame start; [period] is
     * the frame length in refreshes. [tags]/[colors] name and colour each lane's chip.
     */
    fun draw(c: Canvas, w: Float, h: Float, t: Float, tags: Array<String>, colors: IntArray, pattern: FloatArray, period: Float) {
        val lanes = tags.size
        EmuKit.backdrop(c, w, h)
        for (i in 0 until lanes) {
            val tp = laneTop(i)
            Dg.rr(c, l - u, tp, r, tp + laneH, u * 2f, 0x12FFFFFF)
            val s = min(laneH * 0.62f, u * 12f)
            EmuKit.chip(c, l * 0.5f, tp + laneH / 2f, s, colors[i], tags[i], u)
        }
        val bottom = laneTop(lanes - 1) + laneH
        val scroll = t * vs * 0.55f
        c.save()
        c.clipRect(l, top - u * 4f, r, bottom + u * 4f)
        // Refresh deadlines.
        stroke.color = alpha(INK, 0.16f)
        stroke.strokeWidth = u * 0.45f
        stroke.strokeCap = Paint.Cap.BUTT
        val first = floor(scroll / vs).toInt() - 1
        var k = first
        while (true) {
            val x = l + k * vs - scroll
            if (x > r) break
            Dg.dashLine(c, x, top - u * 2f, x, bottom + u * 2f, u * 1.5f)
            k++
        }
        stroke.strokeCap = Paint.Cap.ROUND
        // Frames.
        val cyclePx = period * vs
        var f = floor((scroll - vs) / cyclePx).toInt() - 1
        while (true) {
            val x0 = l + f * cyclePx - scroll
            if (x0 > r) break
            stroke.color = alpha(INK, 0.32f)
            stroke.strokeWidth = u * 0.5f
            c.drawLine(x0, top - u * 2f, x0, bottom + u * 2f, stroke)
            var i = 0
            while (i < pattern.size) {
                block(c, pattern[i].toInt(), x0, pattern[i + 1], pattern[i + 2], pattern[i + 3].toInt(), colors)
                i += 4
            }
            f++
        }
        c.restore()
    }

    private fun block(c: Canvas, lane: Int, x0: Float, from: Float, to: Float, kind: Int, colors: IntArray) {
        val bl = x0 + from * vs + u * 0.35f
        val br = x0 + to * vs - u * 0.35f
        val tp = laneTop(lane) + laneH * 0.16f
        val bt = laneTop(lane) + laneH * 0.84f
        when (kind) {
            WAIT -> {
                // Waiting: hatched outline, nothing done.
                Dg.rrs(c, bl, tp, br, bt, u * 1.5f, alpha(CORAL, 0.75f), u * 0.6f)
                c.save()
                c.clipRect(bl, tp, br, bt)
                stroke.color = alpha(CORAL, 0.35f)
                stroke.strokeWidth = u * 0.6f
                var x = bl - (bt - tp)
                while (x < br) {
                    c.drawLine(x, bt, x + (bt - tp), tp, stroke)
                    x += u * 2.4f
                }
                c.restore()
            }
            else -> {
                val color = when (kind) {
                    COPY -> AMBER
                    ALT -> AMBER
                    else -> colors[lane]
                }
                EmuKit.block(c, bl, tp, br, bt, color, u)
                val deadline = x0 + vs
                if (br > deadline && kind != COPY) {
                    c.save()
                    c.clipRect(max(deadline, bl), tp - u * 2f, br + u * 2f, bt + u * 2f)
                    EmuKit.block(c, bl, tp, br, bt, CORAL, u)
                    c.restore()
                }
                val tag = altTag
                if (kind == ALT && tag != null && br - bl > laneH * 1.6f) {
                    EmuKit.label(c, tag, (bl + br) / 2f, (tp + bt) / 2f, laneH * 0.3f, 0xE60B121B.toInt())
                }
            }
        }
    }
}

/**
 * A small GameCube-era 3D adventure world: a blue sky with a sun and drifting clouds, misty mountains, a
 * sandy path winding through grass, low-poly trees and stone pillars, and an explorer walking away from the
 * camera, with a hearts-and-gems HUD. The camera keeps moving forward. Distance fog, the frustum the game culls
 * objects against and the HUD's horizontal stretch can be changed, which is what several options do.
 */
internal object GcWorld {
    const val SKY_TOP = 0xFF2B68AD.toInt()
    const val SKY_LOW = 0xFFB4D8EA.toInt()
    const val FOG = 0xFFC3DAE6.toInt()
    const val VOID = 0xFF0A111C.toInt()
    private const val GRASS_A = 0xFF5DA444.toInt()
    private const val GRASS_B = 0xFF53983C.toInt()
    private const val PATH_A = 0xFFD9B878.toInt()
    private const val PATH_B = 0xFFCDAB6B.toInt()
    private const val PATH_EDGE = 0xFFA88A55.toInt()
    const val Z_MAX = 15f
    private const val SLOT = 1.25f

    private val p = Paint(Paint.ANTI_ALIAS_FLAG)
    private val path = Path()
    private var sky: Shader? = null
    private var skyKey = 0L

    /** Where the sun is for a frame (l, top, r, b), so effects can find it. */
    fun sunX(l: Float, r: Float, h: Float) = (l + r) / 2f + h * 0.42f
    fun sunY(top: Float, h: Float) = top + h * 0.17f
    fun sunR(h: Float) = h * 0.055f

    private fun pathX(zw: Float) = 1.5f * sin(zw * 0.2f) + 0.6f * sin(zw * 0.47f + 1f)

    /** How much of the sun the passing cloud covers, 0..1, when [sunCloud] is on. */
    fun sunCover(t: Float): Float {
        val k = Dg.frac(t / 5.2f)
        return Dg.window(k, 0.42f, 0.5f, 0.68f, 0.76f)
    }

    /**
     * Draws the world into (l, top, r, b). [fog] 0..1 fades distance into haze (0 shows the end of the drawn
     * world); [cullTan] culls objects outside that horizontal frustum (the game's original 4:3 view);
     * [hudStretch] stretches the HUD sideways around the centre; [jump] lifts the explorer (0..1).
     */
    fun draw(
        c: Canvas, l: Float, top: Float, r: Float, b: Float, t: Float,
        fog: Float = 1f, cullTan: Float = 99f, hud: Boolean = true, hudStretch: Float = 1f,
        hero: Boolean = true, jump: Float = 0f, sunCloud: Boolean = false, speed: Float = 1.5f
    ) {
        val h = b - top
        val cx = (l + r) / 2f
        val horizon = top + h * 0.47f
        val f = h * 0.9f
        val camZ = t * speed
        val camX = pathX(camZ + 2.5f) * 0.85f
        fun gy(z: Float) = horizon + f / z
        p.style = Paint.Style.FILL
        c.save()
        c.clipRect(l, top, r, b)

        // Sky.
        val key = (top.toLong() shl 32) or horizon.toLong()
        if (sky == null || key != skyKey) {
            skyKey = key
            sky = LinearGradient(0f, top, 0f, horizon, SKY_TOP, SKY_LOW, Shader.TileMode.CLAMP)
        }
        p.color = 0xFF000000.toInt()
        p.shader = sky
        c.drawRect(l, top, r, horizon + 1f, p)
        p.shader = null

        // Sun with a halo.
        val sx = sunX(l, r, h)
        val sy = sunY(top, h)
        val sr = sunR(h)
        p.color = 0x30FFF6D8
        c.drawCircle(sx, sy, sr * 3.2f, p)
        p.color = 0x50FFF6D8
        c.drawCircle(sx, sy, sr * 1.8f, p)
        p.color = 0xFFFFFBEA.toInt()
        c.drawCircle(sx, sy, sr, p)

        // Clouds drifting slowly; with [sunCloud] one of them crosses the sun every few seconds.
        for (i in 0 until 4) {
            val span = h * 3.2f
            val x = cx - span / 2f + Dg.frac(GfxKit.hash(i * 7 + 1) + t * 0.012f) * span
            val y = top + h * (0.08f + 0.2f * GfxKit.hash(i * 5 + 2))
            cloud(c, x, y, h * (0.07f + 0.03f * GfxKit.hash(i * 3)), 0xE6FFFFFF.toInt())
        }
        if (sunCloud) {
            val k = Dg.frac(t / 5.2f)
            val x = sx + (k - 0.59f) * h * 2.6f
            cloud(c, x, sy + sr * 0.1f, h * 0.085f, 0xFFF4F8FB.toInt())
        }

        // Mountains: positioned in height units from the centre, so a wider view shows more of them.
        val fogK = fog.coerceIn(0f, 1f)
        ridge(c, l, r, cx, horizon, h, 0.13f, 0.05f, 4.0f, t * 0.01f, EmuKit.mix(0xFF4F79A6.toInt(), FOG, 0.15f + 0.4f * fogK))
        ridge(c, l, r, cx, horizon, h, 0.065f, 0.03f, 7.5f, 1.7f + t * 0.02f, EmuKit.mix(0xFF3F7461.toInt(), FOG, 0.1f + 0.45f * fogK))

        // Beyond the last drawn row: fog hides the end of the world; without it the void shows.
        p.color = EmuKit.mix(VOID, FOG, fogK)
        c.drawRect(l, horizon, r, gy(Z_MAX) + 1f, p)

        // Ground rows, far to near.
        val z0 = 0.42f
        var zw = floor(camZ + Z_MAX).toInt()
        val nearRow = floor(camZ + z0).toInt()
        while (zw >= nearRow) {
            val zn = max(zw - camZ, z0)
            val zf = min(zw + 1f - camZ, Z_MAX)
            if (zf > zn) {
                val yn = min(gy(zn), b + 1f)
                val yf = gy(zf)
                val mid = (zn + zf) / 2f
                val haze = fogK * Dg.smooth(3.5f, Z_MAX - 1f, mid)
                p.color = EmuKit.mix(if (zw and 1 == 0) GRASS_A else GRASS_B, FOG, haze)
                c.drawRect(l, yf, r, yn + 1f, p)
                val xn = pathX(zw.toFloat()) - camX
                val xf = pathX(zw + 1f) - camX
                quad(c, cx, f, xn - 1.05f, xn + 1.05f, xf - 1.05f, xf + 1.05f, zn, zf, yn, yf, EmuKit.mix(PATH_EDGE, FOG, haze))
                quad(c, cx, f, xn - 0.85f, xn + 0.85f, xf - 0.85f, xf + 0.85f, zn, zf, yn, yf, EmuKit.mix(if (zw and 1 == 0) PATH_A else PATH_B, FOG, haze))
            }
            zw--
        }

        // Objects, far to near.
        var s = floor((camZ + Z_MAX) / SLOT).toInt()
        val sNear = floor((camZ + 0.5f) / SLOT).toInt()
        while (s >= sNear) {
            val zws = s * SLOT
            val z = zws - camZ
            if (z > 0.55f && z <= Z_MAX) {
                val side = if (GfxKit.hash(s * 3 + 1) > 0.5f) 1f else -1f
                val x = pathX(zws) + side * (1.7f + GfxKit.hash(s * 5 + 2) * 5.2f) - camX
                val type = (GfxKit.hash(s * 7 + 3) * 3f).toInt()
                val radius = if (type == 2) 0.45f else 0.75f
                if (abs(x) - radius <= cullTan * z) {
                    val haze = fogK * Dg.smooth(3.5f, Z_MAX - 1f, z)
                    // Without fog, objects simply pop in at the draw distance.
                    val sx0 = cx + x * f / z
                    val k = f / z
                    if (sx0 + radius * k * 1.4f > l && sx0 - radius * k * 1.4f < r) {
                        when (type) {
                            2 -> pillar(c, sx0, gy(z), k, haze)
                            else -> tree(c, sx0, gy(z), k, haze, GfxKit.hash(s * 11))
                        }
                    }
                }
            }
            s--
        }

        if (hero) explorer(c, cx, b - h * 0.035f, h, t, jump)
        if (hud) hud(c, cx, top, h, hudStretch)
        c.restore()
    }

    private fun quad(
        c: Canvas, cx: Float, f: Float, xn0: Float, xn1: Float, xf0: Float, xf1: Float,
        zn: Float, zf: Float, yn: Float, yf: Float, color: Int
    ) {
        path.reset()
        path.moveTo(cx + xn0 * f / zn, yn)
        path.lineTo(cx + xn1 * f / zn, yn)
        path.lineTo(cx + xf1 * f / zf, yf)
        path.lineTo(cx + xf0 * f / zf, yf)
        path.close()
        p.color = color
        c.drawPath(path, p)
    }

    private fun ridge(c: Canvas, l: Float, r: Float, cx: Float, horizon: Float, h: Float, base: Float, amp: Float, freq: Float, shift: Float, color: Int) {
        path.reset()
        path.moveTo(l, horizon + 1f)
        val steps = 48
        for (i in 0..steps) {
            val x = l + (r - l) * i / steps
            val q = (x - cx) / h
            val y = horizon - h * (base + amp * sin(q * freq + shift) + amp * 0.5f * sin(q * freq * 2.7f + 0.8f + shift))
            path.lineTo(x, y)
        }
        path.lineTo(r, horizon + 1f)
        path.close()
        p.color = color
        c.drawPath(path, p)
    }

    private fun cloud(c: Canvas, x: Float, y: Float, s: Float, color: Int) {
        p.color = color
        c.drawCircle(x - s * 0.9f, y + s * 0.15f, s * 0.6f, p)
        c.drawCircle(x, y - s * 0.1f, s * 0.8f, p)
        c.drawCircle(x + s * 0.85f, y + s * 0.15f, s * 0.55f, p)
        Dg.rr(c, x - s * 1.4f, y + s * 0.05f, x + s * 1.35f, y + s * 0.62f, s * 0.3f, color)
    }

    /** A low-poly pine: trunk and three tiers with a lit and a shaded half. */
    private fun tree(c: Canvas, x: Float, ground: Float, k: Float, haze: Float, seed: Float) {
        val hgt = (2.0f + seed * 0.8f) * k
        val rad = 0.7f * k
        p.color = EmuKit.mix(0xFF6B4A2E.toInt(), FOG, haze)
        c.drawRect(x - rad * 0.14f, ground - hgt * 0.3f, x + rad * 0.14f, ground, p)
        for (i in 0 until 3) {
            val tb = ground - hgt * (0.22f + i * 0.24f)
            val tt = tb - hgt * 0.42f
            val tw = rad * (1f - i * 0.22f)
            path.reset(); path.moveTo(x, tt); path.lineTo(x - tw, tb); path.lineTo(x, tb); path.close()
            p.color = EmuKit.mix(0xFF3E8A3A.toInt(), FOG, haze)
            c.drawPath(path, p)
            path.reset(); path.moveTo(x, tt); path.lineTo(x + tw, tb); path.lineTo(x, tb); path.close()
            p.color = EmuKit.mix(0xFF2C6A2E.toInt(), FOG, haze)
            c.drawPath(path, p)
        }
    }

    /** A weathered stone pillar with a capital. */
    private fun pillar(c: Canvas, x: Float, ground: Float, k: Float, haze: Float) {
        val hgt = 2.3f * k
        val rad = 0.32f * k
        p.color = EmuKit.mix(0xFFB7B2A6.toInt(), FOG, haze)
        c.drawRect(x - rad, ground - hgt, x, ground, p)
        p.color = EmuKit.mix(0xFF8D887E.toInt(), FOG, haze)
        c.drawRect(x, ground - hgt, x + rad, ground, p)
        p.color = EmuKit.mix(0xFFCFCABD.toInt(), FOG, haze)
        c.drawRect(x - rad * 1.45f, ground - hgt - rad * 0.55f, x + rad * 1.45f, ground - hgt, p)
        c.drawRect(x - rad * 1.3f, ground - rad * 0.4f, x + rad * 1.3f, ground, p)
    }

    /** The explorer seen from behind: backpack, scarf, walking legs; [jump] lifts them. */
    private fun explorer(c: Canvas, cx: Float, feet: Float, h: Float, t: Float, jump: Float) {
        val s = h * 0.24f
        val step = sin(t * 7f)
        val lift = jump * s * 0.55f
        val bob = abs(step) * s * 0.025f * (1f - jump)
        val y0 = feet - lift - bob
        // Shadow stays on the ground.
        p.color = 0x55000000
        rect.set(cx - s * 0.32f * (1f - jump * 0.4f), feet - s * 0.05f, cx + s * 0.32f * (1f - jump * 0.4f), feet + s * 0.04f)
        c.drawOval(rect, p)
        // Legs: one steps forward (shorter on screen) while the other pushes off.
        p.color = 0xFF2F3B52.toInt()
        val stride = step * s * 0.045f * (1f - jump)
        c.drawRect(cx - s * 0.16f, y0 - s * 0.34f, cx - s * 0.03f, y0 - max(0f, stride), p)
        c.drawRect(cx + s * 0.03f, y0 - s * 0.34f, cx + s * 0.16f, y0 - max(0f, -stride), p)
        // Jacket.
        p.color = 0xFF2E8C8A.toInt()
        rect.set(cx - s * 0.24f, y0 - s * 0.78f, cx + s * 0.24f, y0 - s * 0.3f)
        c.drawRoundRect(rect, s * 0.1f, s * 0.1f, p)
        // Backpack.
        p.color = 0xFFD9963B.toInt()
        rect.set(cx - s * 0.17f, y0 - s * 0.74f, cx + s * 0.17f, y0 - s * 0.4f)
        c.drawRoundRect(rect, s * 0.06f, s * 0.06f, p)
        p.color = 0xFFB0752A.toInt()
        c.drawRect(cx - s * 0.17f, y0 - s * 0.56f, cx + s * 0.17f, y0 - s * 0.52f, p)
        // Scarf and head.
        p.color = 0xFFE0533F.toInt()
        rect.set(cx - s * 0.15f, y0 - s * 0.84f, cx + s * 0.15f, y0 - s * 0.76f)
        c.drawRoundRect(rect, s * 0.04f, s * 0.04f, p)
        val wave = sin(t * 5f) * s * 0.04f
        path.reset()
        path.moveTo(cx + s * 0.1f, y0 - s * 0.8f)
        path.lineTo(cx + s * 0.32f, y0 - s * 0.74f + wave)
        path.lineTo(cx + s * 0.3f, y0 - s * 0.68f + wave)
        path.close()
        c.drawPath(path, p)
        p.color = 0xFF3A2A22.toInt()
        c.drawCircle(cx, y0 - s * 0.95f, s * 0.14f, p)
    }

    /** Three hearts on the left and a gem counter on the right of the game's 4:3 frame. */
    private fun hud(c: Canvas, cx: Float, top: Float, h: Float, stretch: Float) {
        c.save()
        c.scale(stretch, 1f, cx, 0f)
        val half = h * 2f / 3f
        val y = top + h * 0.09f
        val s = h * 0.045f
        for (i in 0 until 3) {
            val x = cx - half + h * 0.07f + i * s * 2.3f
            heart(c, x, y, s, if (i < 2) 0xFFE5484D.toInt() else 0xFF5A2A30.toInt())
        }
        val gx = cx + half - h * 0.2f
        path.reset()
        path.moveTo(gx, y - s); path.lineTo(gx + s * 0.7f, y); path.lineTo(gx, y + s); path.lineTo(gx - s * 0.7f, y); path.close()
        p.color = 0xFF39C6B5.toInt()
        c.drawPath(path, p)
        p.color = 0x88FFFFFF.toInt()
        path.reset()
        path.moveTo(gx, y - s); path.lineTo(gx + s * 0.7f, y); path.lineTo(gx, y); path.close()
        c.drawPath(path, p)
        EmuKit.text.textSize = s * 1.7f
        EmuKit.text.textAlign = Paint.Align.LEFT
        EmuKit.text.color = 0x99000000.toInt()
        c.drawText("42", gx + s * 1.05f, y + s * 0.7f, EmuKit.text)
        EmuKit.text.color = INK
        c.drawText("42", gx + s * 0.95f, y + s * 0.6f, EmuKit.text)
        EmuKit.text.textAlign = Paint.Align.CENTER
        c.restore()
    }

    private fun heart(c: Canvas, x: Float, y: Float, s: Float, color: Int) {
        p.color = 0x66000000
        heartPath(x + s * 0.1f, y + s * 0.12f, s)
        c.drawPath(path, p)
        p.color = color
        heartPath(x, y, s)
        c.drawPath(path, p)
    }

    private fun heartPath(x: Float, y: Float, s: Float) {
        path.reset()
        path.moveTo(x, y + s * 0.85f)
        path.cubicTo(x - s * 1.25f, y - s * 0.05f, x - s * 0.6f, y - s * 0.95f, x, y - s * 0.35f)
        path.cubicTo(x + s * 0.6f, y - s * 0.95f, x + s * 1.25f, y - s * 0.05f, x, y + s * 0.85f)
        path.close()
    }

    /** The world rendered into an offscreen bitmap at a fixed size, reused while the time stays the same. */
    class Shot(private val factor: Float) {
        private var bmp: Bitmap? = null
        private var cv: Canvas? = null
        private var lastT = Float.NaN
        private var lastFog = -1f

        fun get(w: Float, h: Float, t: Float, fog: Float = 1f): Bitmap {
            val bw = max(8, (w * factor).toInt())
            val bh = max(8, (h * factor).toInt())
            var b = bmp
            if (b == null || b.width != bw || b.height != bh) {
                b = Bitmap.createBitmap(bw, bh, Bitmap.Config.ARGB_8888)
                bmp = b
                cv = Canvas(b)
                lastT = Float.NaN
            }
            if (t != lastT || fog != lastFog) {
                cv!!.drawColor(0xFF000000.toInt())
                draw(cv!!, 0f, 0f, bw.toFloat(), bh.toFloat(), t, fog = fog)
                lastT = t
                lastFog = fog
            }
            return b
        }
    }
}

/**
 * The stone-and-moss wall texture used by the texture-pack previews: [hi] is a detailed replacement-pack
 * texture, [lo] the same picture at the console's original 32×20 texels.
 */
internal object DgTextures {
    private var hiBmp: Bitmap? = null
    private var loBmp: Bitmap? = null

    val hi: Bitmap get() = hiBmp ?: build().also { hiBmp = it }
    val lo: Bitmap get() = loBmp ?: Bitmap.createScaledBitmap(hi, 32, 20, true).also { loBmp = it }

    private fun noise(x: Int, y: Int, s: Int): Float = GfxKit.hash(x * 73 + y * 151 + s * 997)

    private fun build(): Bitmap {
        val tw = 256
        val th = 160
        val px = IntArray(tw * th)
        val rowH = 32
        for (y in 0 until th) {
            val row = y / rowH
            val shift = if (row % 2 == 0) 0 else 40
            for (x in 0 until tw) {
                val bx = (x + shift) % 80
                val by = y % rowH
                val brick = (x + shift) / 80 + row * 7
                val mortar = by < 3 || bx < 3
                // Bevel: lighter top-left edges, darker bottom-right ones.
                val bevel = when {
                    by in 3..5 || bx in 3..5 -> 0.12f
                    by > rowH - 4 || bx > 76 -> -0.14f
                    else -> 0f
                }
                val grain = (noise(x, y, 1) - 0.5f) * 0.16f + (noise(x / 3, y / 3, 2) - 0.5f) * 0.14f
                val tone = (GfxKit.hash(brick * 31) - 0.5f) * 0.18f
                var base = if (mortar) 0xFF6D675C.toInt() else EmuKit.mix(0xFF9A8F7B.toInt(), 0xFF7E8590.toInt(), GfxKit.hash(brick * 17))
                // Moss creeping along the lower bricks and the mortar.
                val moss = Dg.smooth(0.55f, 0.95f, y / th.toFloat()) * Dg.smooth(0.35f, 0.75f, noise(x / 6, y / 6, 3))
                if (moss > 0f) base = EmuKit.mix(base, 0xFF4F7A36.toInt(), moss * (if (mortar) 1f else 0.7f))
                // A crack across one brick.
                val crack = !mortar && brick % 5 == 2 && abs((bx - 10) * 0.45f - by + 8 + sin(bx * 0.5f) * 1.5f) < 0.9f
                val k = (1f + grain + tone + bevel).coerceIn(0.4f, 1.4f)
                val col = if (crack) 0xFF3B362F.toInt() else base
                val r = (((col shr 16) and 0xFF) * k).toInt().coerceIn(0, 255)
                val g = (((col shr 8) and 0xFF) * k).toInt().coerceIn(0, 255)
                val b = ((col and 0xFF) * k).toInt().coerceIn(0, 255)
                px[y * tw + x] = (0xFF shl 24) or (r shl 16) or (g shl 8) or b
            }
        }
        return Bitmap.createBitmap(px, tw, th, Bitmap.Config.ARGB_8888)
    }
}

/** Soft sparks and a ring: a brand-new effect appearing on screen (it needs a new shader). */
internal fun dgBurst(c: Canvas, cx: Float, cy: Float, s: Float, k: Float) {
    if (k <= 0f || k >= 1f) return
    val fade = 1f - Dg.smooth(0.5f, 1f, k)
    val grow = Dg.smooth(0f, 0.6f, k)
    stroke.color = alpha(0xFFFFD36B.toInt(), 0.9f * fade)
    stroke.strokeWidth = s * 0.08f * (1f - grow * 0.6f)
    c.drawCircle(cx, cy, s * (0.2f + grow), stroke)
    stroke.color = alpha(TEAL, 0.8f * fade)
    stroke.strokeWidth = s * 0.05f
    c.drawCircle(cx, cy, s * (0.1f + grow * 0.7f), stroke)
    for (i in 0 until 10) {
        val a = i * (2f * PI.toFloat() / 10f) + GfxKit.hash(i) * 0.4f
        val d0 = s * (0.15f + grow * 0.9f)
        val d1 = d0 + s * 0.22f * fade
        stroke.color = alpha(if (i % 2 == 0) 0xFFFFE6A0.toInt() else 0xFFFFB648.toInt(), fade)
        stroke.strokeWidth = s * 0.05f
        c.drawLine(cx + cos(a) * d0, cy + sin(a) * d0, cx + cos(a) * d1, cy + sin(a) * d1, stroke)
    }
    fill.color = alpha(0xFFFFF4D0.toInt(), 0.85f * fade)
    c.drawCircle(cx, cy, s * 0.16f * (1f - grow * 0.5f), fill)
}

/** A spinning gear with a coral halo: shaders being compiled right now. */
internal fun dgCompiling(c: Canvas, cx: Float, cy: Float, r: Float, t: Float, k: Float) {
    if (k <= 0.01f) return
    EmuKit.glow(c, cx, cy, r * 0.9f, alpha(CORAL, 0.5f * k), k)
    fill.color = alpha(0xE60B121B.toInt(), k)
    c.drawCircle(cx, cy, r * 1.25f, fill)
    EmuKit.gear(c, cx, cy, r, alpha(AMBER, k), t * 0.8f)
}
