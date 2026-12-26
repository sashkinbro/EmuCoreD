// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import kotlin.math.PI
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin

/*
 * 3DS system and audio previews: CPU JIT and clock, the console model, region, the region-free patch,
 * system language, the DSP, audio stretching, realtime audio, volume, microphone input and the SD card.
 */

/** The 3DS screens stacked on the left part of the panel, [share] of its width. */
private fun leftScreens(w: Float, h: Float, share: Float = 0.42f) {
    Hh.r2.set(w * 0.04f, h * 0.06f, w * share, h * 0.94f)
    Hh.stacked(RectF(Hh.r2), ds = false, gapK = 0.08f)
}

/** Draws the stacked screens with bezels: the game slowed or stepped by [gameT], the menu live. */
private fun drawStacked(c: Canvas, gameT: Float, t: Float) {
    val top = RectF(Hh.top)
    val bottom = RectF(Hh.bottom)
    Hh.bezel(c, top)
    Hh.bezel(c, bottom)
    Hh.world(c, top, gameT)
    Hh.touch(c, bottom, t)
}

private val ARM_OPS = arrayOf("LDR", "ADD", "CMP", "BNE", "STR")

/**
 * CPU JIT: the interpreter reads the game's ARM code one instruction at a time (a cursor steps through it,
 * the game crawls at a fraction of its speed); the JIT turns the block into native code once and runs it
 * at full speed.
 */
internal val n3dsCpuJitDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    leftScreens(w, h)
    val gameT = if (after) t else floor(t * 6f) / 6f * 0.3f
    drawStacked(c, gameT, t)
    val l = w * 0.5f
    val r = w * 0.95f
    val top = h * 0.08f
    val bottom = h * 0.66f
    Ck.card(c, l, top, r, bottom, 8f * Ck.d)
    val n = ARM_OPS.size
    val lh = (bottom - top - 10f * Ck.d) / n
    val ts = min(lh * 0.52f, 11f * Ck.d)
    val step = floor(t * 4f).toInt() % n
    if (after) {
        Hh.r.set(l + 4f * Ck.d, top + 4f * Ck.d, r - 4f * Ck.d, bottom - 4f * Ck.d)
        Ck.fill.color = Ck.alpha(Ck.AMBER, 0.14f + 0.06f * sin(t * 4f))
        c.drawRoundRect(Hh.r, 6f * Ck.d, 6f * Ck.d, Ck.fill)
        Ck.stroke.color = Ck.alpha(Ck.AMBER, 0.8f)
        Ck.stroke.strokeWidth = 1.6f * Ck.d
        c.drawRoundRect(Hh.r, 6f * Ck.d, 6f * Ck.d, Ck.stroke)
    }
    for (i in 0 until n) {
        val y = top + 5f * Ck.d + lh * (i + 0.5f)
        val cur = !after && i == step
        if (cur) {
            Hh.r.set(l + 3f * Ck.d, y - lh * 0.42f, r - 3f * Ck.d, y + lh * 0.42f)
            Ck.fill.color = Ck.alpha(Ck.TEAL, 0.22f)
            c.drawRoundRect(Hh.r, 4f * Ck.d, 4f * Ck.d, Ck.fill)
            Ck.arrowHead(c, l + 8f * Ck.d, y, 4f * Ck.d, 0f, Ck.TEAL)
        }
        val color = when {
            after -> Ck.AMBER
            cur -> Ck.INK
            else -> Ck.MUTED
        }
        Ck.label(c, ARM_OPS[i], l + 15f * Ck.d, y, ts, color, Paint.Align.LEFT)
        Ck.fill.color = Ck.alpha(color, 0.4f)
        val bx = l + 15f * Ck.d + ts * 2.5f
        Hh.r.set(bx, y - ts * 0.18f, bx + (r - bx - 8f * Ck.d) * (0.4f + 0.45f * Hh.hash(i * 5 + 2)), y + ts * 0.18f)
        if (Hh.r.width() > 0f) c.drawRoundRect(Hh.r, ts * 0.18f, ts * 0.18f, Ck.fill)
    }
    // Game speed.
    val speed = if (after) 1f else 0.3f + 0.03f * sin(t * 5f)
    val color = if (after) Ck.GREEN else Ck.AMBER
    val gy = h * 0.84f
    val gr = min(h * 0.12f, w * 0.07f)
    EmuKit.gauge(c, l + gr + 6f * Ck.d, gy + gr * 0.4f, gr, speed, color, h / 100f)
    Ck.label(c, "${(speed * 100f).toInt()}%", l + gr * 2f + 16f * Ck.d, gy, 13f * Ck.d, color, Paint.Align.LEFT)
}

/**
 * CPU clock: at 100% a busy scene overloads the emulated CPU and the game slows down; at 200% the emulated
 * CPU keeps up, at the cost of more work for the phone's own CPU.
 */
internal val n3dsCpuClockDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    leftScreens(w, h, 0.46f)
    val gameT = if (after) t else floor(t * 20f) / 20f * 0.68f
    drawStacked(c, gameT, t)
    Hh.cornerTag(c, Hh.top, if (after) "30 fps" else "20 fps", if (after) Ck.GREEN else Ck.AMBER, right = true, size = 8f * Ck.d)
    // The emulated clock as a dial.
    val cx = w * 0.73f
    val cy = h * 0.42f
    val rr = min(h * 0.22f, w * 0.15f)
    val v = if (after) 0.95f else 0.5f
    EmuKit.gauge(c, cx, cy, rr, v, if (after) Ck.AMBER else Ck.TEAL, h / 100f)
    Ck.label(c, if (after) "200%" else "100%", cx, cy + rr * 0.42f, 12f * Ck.d, Ck.INK)
    // The phone's own CPU load.
    val load = if (after) 0.86f + 0.04f * sin(t * 3f) else 0.45f + 0.04f * sin(t * 3f)
    val my = h * 0.8f
    val ml = w * 0.55f
    GfxIcons.chip(c, ml + 8f * Ck.d, my, 12f * Ck.d, if (after) Ck.AMBER else Ck.GREEN, gpu = false)
    GfxIcons.meter(c, ml + 20f * Ck.d, my - 3f * Ck.d, w * 0.95f - ml - 20f * Ck.d, 6f * Ck.d, load, if (after) Ck.AMBER else Ck.GREEN)
}

/**
 * System model: the original 3DS (two fast-enough cores, 128 MB) or the New 3DS with its C-stick, ZL / ZR
 * and faster four-core CPU with 256 MB, which some games need.
 */
internal val n3dsModelDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val s = h * 0.86f
    val cx = w * 0.3f
    Hh.console(c, cx, h / 2f, s, newModel = after)
    Hh.world(c, Hh.top, t)
    Hh.touch(c, Hh.bottom, t)
    if (after) {
        // Highlight the New 3DS extras: the C-stick nub and the ZL / ZR buttons.
        val k = s / 100f
        val pulse = 0.5f + 0.5f * sin(t * 3f)
        val rx = cx + 90f * k * 0.38f
        val by = h / 2f - 50f * k + 52f * k
        Ck.stroke.color = Ck.alpha(Ck.AMBER, 0.5f + 0.4f * pulse)
        Ck.stroke.strokeWidth = 1.4f * Ck.d
        c.drawCircle(rx - 6.4f * k, by + 5f * k, 3.2f * k, Ck.stroke)
    }
    val color = if (after) Ck.AMBER else Ck.TEAL
    val l = w * 0.6f
    val ts = 11f * Ck.d
    // Cores.
    GfxIcons.chip(c, l + 9f * Ck.d, h * 0.26f, 14f * Ck.d, color, gpu = false)
    Hh.cells(c, l + 22f * Ck.d, h * 0.26f, 9f * Ck.d, 4, if (after) 4 else 2, color)
    Ck.label(c, if (after) "804 MHz" else "268 MHz", l, h * 0.44f, ts, Ck.INK, Paint.Align.LEFT)
    // Memory.
    Ck.fill.color = Ck.alpha(color, 0.85f)
    Hh.r.set(l, h * 0.6f, l + 18f * Ck.d, h * 0.6f + 9f * Ck.d)
    c.drawRoundRect(Hh.r, 2f * Ck.d, 2f * Ck.d, Ck.fill)
    Ck.fill.color = 0xFF0E151F.toInt()
    for (i in 0 until 4) c.drawRect(l + 2.5f * Ck.d + i * 4f * Ck.d, h * 0.6f + 2.5f * Ck.d, l + 4.5f * Ck.d + i * 4f * Ck.d, h * 0.6f + 6.5f * Ck.d, Ck.fill)
    Ck.label(c, if (after) "256 MB" else "128 MB", l + 24f * Ck.d, h * 0.6f + 4.5f * Ck.d, ts, Ck.INK, Paint.Align.LEFT)
}

private val REGIONS = arrayOf("JPN", "USA", "EUR")
private val REGION_COLORS = intArrayOf(0xFFFF8C5A.toInt(), 0xFF78A6FF.toInt(), 0xFFFFD166.toInt())

/** A round "!" warning mark. */
private fun warn(c: Canvas, x: Float, y: Float, r: Float, color: Int) {
    Ck.glow(c, x, y, r, color, 0.5f)
    Ck.fill.color = color
    c.drawCircle(x, y, r, Ck.fill)
    Ck.stroke.color = 0xFF0E151F.toInt()
    Ck.stroke.strokeWidth = r * 0.26f
    c.drawLine(x, y - r * 0.5f, x, y + r * 0.1f, Ck.stroke)
    Ck.fill.color = 0xFF0E151F.toInt()
    c.drawCircle(x, y + r * 0.45f, r * 0.14f, Ck.fill)
}

/**
 * System region: game cards from different regions go in. Auto makes the console report each game's own
 * region; a fixed region (Europe) stays the same, so a game from elsewhere sees a foreign console.
 */
internal val n3dsRegionDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val idx = floor(t / 2.6f).toInt() % 3
    val p = Ck.frac(t / 2.6f)
    val cartX = w * 0.18f
    val cy = h * 0.55f
    val cs = h * 0.34f
    val slide = Ck.ease(p / 0.2f)
    Hh.cartridge(c, cartX - (1f - slide) * w * 0.08f, cy, cs, REGIONS[idx], REGION_COLORS[idx], slide)
    val cx = w * 0.66f
    val s = h * 0.7f
    Hh.console(c, cx, h * 0.54f, s)
    Hh.world(c, Hh.top, t)
    Hh.touch(c, Hh.bottom, t)
    val sys = if (after) 2 else idx
    Ck.tag(c, REGIONS[sys], cx, h * 0.09f, 11f * Ck.d, REGION_COLORS[sys])
    val ok = sys == idx
    val mx = (cartX + cs * 0.5f + cx - s * 0.45f) / 2f
    Hh.link(c, cartX + cs * 0.45f, cy, cx - s * 0.47f, cy, Ck.alpha(if (ok) Ck.GREEN else Ck.AMBER, 0.6f))
    val show = Ck.window(p, 0.2f, 1f, 0.08f)
    if (show > 0f) {
        if (ok) Ck.check(c, mx, cy, 9f * Ck.d, Ck.GREEN, show) else warn(c, mx, cy, 9f * Ck.d * show, Ck.AMBER)
    }
}

/**
 * Region-free patch: a Japanese game card in a European console. Off, the region check blocks it and the
 * screen stays dark; on, the patch lets it start.
 */
internal val n3dsRegionFreeDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val cartX = w * 0.18f
    val cy = h * 0.55f
    val cs = h * 0.34f
    Hh.cartridge(c, cartX, cy, cs, "JPN", REGION_COLORS[0])
    val cx = w * 0.66f
    val s = h * 0.7f
    Hh.console(c, cx, h * 0.54f, s)
    Ck.tag(c, "EUR", cx, h * 0.09f, 11f * Ck.d, REGION_COLORS[2])
    val p = Ck.frac(t / 3.5f)
    val boot = Ck.ease((p - 0.2f) / 0.2f)
    if (after) {
        Hh.world(c, Hh.top, t)
        Ck.fill.color = Ck.alpha(Ck.BLACK, 1f - boot)
        c.drawRect(Hh.top, Ck.fill)
        Hh.touch(c, Hh.bottom, t)
        Ck.fill.color = Ck.alpha(Ck.BLACK, 1f - boot)
        c.drawRect(Hh.bottom, Ck.fill)
    } else {
        Ck.fill.color = 0xFF0B1017.toInt()
        c.drawRect(Hh.top, Ck.fill)
        c.drawRect(Hh.bottom, Ck.fill)
        Ck.ban(c, Hh.top.centerX(), Hh.top.centerY(), Hh.top.height() * 0.3f, Ck.RED, Ck.window(p, 0.15f, 1f, 0.1f))
    }
    val mx = (cartX + cs * 0.45f + cx - s * 0.47f) / 2f
    Hh.link(c, cartX + cs * 0.45f, cy, cx - s * 0.47f, cy, Ck.alpha(if (after) Ck.TEAL else Ck.RED, 0.6f))
    if (after) {
        // The patch: a shield over the link.
        val r = 10f * Ck.d
        Ck.glow(c, mx, cy, r, Ck.TEAL, 0.6f)
        Ck.path.reset()
        Ck.path.moveTo(mx, cy - r)
        Ck.path.lineTo(mx + r * 0.85f, cy - r * 0.6f)
        Ck.path.cubicTo(mx + r * 0.85f, cy + r * 0.3f, mx + r * 0.4f, cy + r * 0.8f, mx, cy + r)
        Ck.path.cubicTo(mx - r * 0.4f, cy + r * 0.8f, mx - r * 0.85f, cy + r * 0.3f, mx - r * 0.85f, cy - r * 0.6f)
        Ck.path.close()
        Ck.fill.color = Ck.TEAL
        c.drawPath(Ck.path, Ck.fill)
        Ck.stroke.color = 0xFF0E151F.toInt()
        Ck.stroke.strokeWidth = r * 0.22f
        c.drawLine(mx - r * 0.35f, cy, mx - r * 0.05f, cy + r * 0.3f, Ck.stroke)
        c.drawLine(mx - r * 0.05f, cy + r * 0.3f, mx + r * 0.4f, cy - r * 0.3f, Ck.stroke)
    } else {
        Ck.ban(c, mx, cy, 9f * Ck.d, Ck.RED)
    }
}

/**
 * A line of Latin-like words (letters of x-height, ascenders and descenders, with spaces) or of CJK-like
 * characters (square glyphs built from strokes, no spaces), revealed up to [reveal].
 */
private fun scriptLine(c: Canvas, l: Float, y: Float, maxW: Float, size: Float, cjk: Boolean, seed: Int, reveal: Float, color: Int) {
    val limit = l + maxW * reveal
    val end = l + maxW
    Ck.stroke.color = color
    Ck.fill.color = color
    var x = l
    var i = 0
    if (cjk) {
        val g = size * 1.05f
        Ck.stroke.strokeWidth = max(1f, size * 0.11f)
        while (x + g <= end && x + g <= limit + g * 0.5f) {
            cjkGlyph(c, x, y, g, (Hh.hash(seed * 31 + i) * 6f).toInt())
            x += g * 1.18f
            i++
        }
        return
    }
    val lw = size * 0.36f
    val gap = size * 0.09f
    val base = y + size * 0.3f
    while (x < end) {
        val letters = 2 + (Hh.hash(seed * 17 + i) * 6f).toInt()
        if (x + letters * (lw + gap) > end) break
        for (k in 0 until letters) {
            if (x > limit) return
            val v = Hh.hash(seed * 7 + i * 13 + k)
            val top = when {
                v < 0.2f -> base - size * 0.82f
                else -> base - size * 0.52f
            }
            val bottom = if (v in 0.2f..0.3f) base + size * 0.25f else base
            Hh.r.set(x, top, x + lw, bottom)
            c.drawRoundRect(Hh.r, lw * 0.4f, lw * 0.4f, Ck.fill)
            x += lw + gap
        }
        x += size * 0.4f
        i++
    }
}

/** One CJK-like character in a [g]-sized cell whose left edge is [x] and middle is [y]. */
private fun cjkGlyph(c: Canvas, x: Float, y: Float, g: Float, kind: Int) {
    val x0 = x + g * 0.08f
    val x1 = x + g * 0.92f
    val y0 = y - g * 0.44f
    val y1 = y + g * 0.44f
    val mx = (x0 + x1) / 2f
    val st = Ck.stroke
    when (kind) {
        0 -> { // a box split in two
            c.drawRect(x0 + g * 0.1f, y0, x1 - g * 0.1f, y1, st)
            c.drawLine(x0 + g * 0.1f, y, x1 - g * 0.1f, y, st)
        }
        1 -> { // a cross with a top bar
            c.drawLine(x0 + g * 0.15f, y0 + g * 0.08f, x1 - g * 0.15f, y0 + g * 0.08f, st)
            c.drawLine(x0, y + g * 0.05f, x1, y + g * 0.05f, st)
            c.drawLine(mx, y0, mx, y1, st)
        }
        2 -> { // a person radical and a box
            c.drawLine(x0 + g * 0.22f, y0, x0, y - g * 0.08f, st)
            c.drawLine(x0 + g * 0.14f, y - g * 0.2f, x0 + g * 0.14f, y1, st)
            c.drawRect(x0 + g * 0.38f, y0 + g * 0.12f, x1, y1 - g * 0.06f, st)
            c.drawLine(x0 + g * 0.38f, y + g * 0.04f, x1, y + g * 0.04f, st)
        }
        3 -> { // three bars
            c.drawLine(x0 + g * 0.18f, y0 + g * 0.06f, x1 - g * 0.18f, y0 + g * 0.06f, st)
            c.drawLine(x0 + g * 0.1f, y, x1 - g * 0.1f, y, st)
            c.drawLine(x0, y1 - g * 0.04f, x1, y1 - g * 0.04f, st)
        }
        4 -> { // a big figure
            c.drawLine(x0, y - g * 0.12f, x1, y - g * 0.12f, st)
            c.drawLine(mx, y0, mx, y - g * 0.12f, st)
            c.drawLine(mx, y - g * 0.12f, x0 + g * 0.04f, y1, st)
            c.drawLine(mx, y - g * 0.12f, x1 - g * 0.04f, y1, st)
        }
        else -> { // a kana-like loop with a stroke through it
            Hh.r.set(x0 + g * 0.06f, y0 + g * 0.1f, x1 - g * 0.06f, y1)
            c.drawArc(Hh.r, 200f, 290f, false, st)
            c.drawLine(mx - g * 0.05f, y0 + g * 0.12f, mx - g * 0.2f, y1 - g * 0.1f, st)
        }
    }
}

/**
 * System language: the game's dialogue box types out its line in a Latin script (English) or in Japanese
 * characters, the language the console reports.
 */
internal val n3dsLanguageDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    Hh.r2.set(w * 0.1f, h * 0.05f, w * 0.9f, h * 0.95f)
    Hh.stacked(RectF(Hh.r2), ds = false, gapK = 0.06f)
    val top = RectF(Hh.top)
    Hh.bezel(c, top)
    Hh.bezel(c, Hh.bottom)
    Hh.world(c, top, t, speed = 0.4f, coins = false)
    Hh.touch(c, Hh.bottom, t)
    // The dialogue box over the lower part of the upper screen.
    val th = top.height()
    Hh.r.set(top.left + th * 0.05f, top.bottom - th * 0.4f, top.right - th * 0.05f, top.bottom - th * 0.05f)
    val box = RectF(Hh.r)
    Ck.fill.color = 0xEB0F1822.toInt()
    c.drawRoundRect(box, th * 0.05f, th * 0.05f, Ck.fill)
    Ck.stroke.color = 0x66FFFFFF
    Ck.stroke.strokeWidth = Ck.d
    c.drawRoundRect(box, th * 0.05f, th * 0.05f, Ck.stroke)
    val p = Ck.frac(t / 4f)
    val size = box.height() * 0.26f
    val l = box.left + box.height() * 0.18f
    val maxW = box.width() - box.height() * 0.36f
    val r1 = Ck.ease(p / 0.35f)
    val r2 = Ck.ease((p - 0.35f) / 0.35f)
    scriptLine(c, l, box.top + box.height() * 0.32f, maxW, size, after, 3, r1, Ck.INK)
    if (r2 > 0f) scriptLine(c, l, box.top + box.height() * 0.68f, maxW * 0.7f, size, after, 8, r2, Ck.INK)
    Hh.cornerTag(c, top, if (after) "JA" else "EN", Ck.TEAL, right = true, size = 9f * Ck.d)
}

/**
 * Audio emulation: HLE stands in for the 3DS sound chip with a quick shortcut (light CPU load); LLE runs the
 * chip's own program instruction by instruction (many busy cells, heavy CPU load).
 */
internal val n3dsAudioEmulationDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val u = h / 100f
    val cx = w * 0.24f
    val cy = h * 0.4f
    val s = h * 0.42f
    if (after) {
        // The DSP itself, every unit busy.
        Ck.card(c, cx - s / 2f, cy - s / 2f, cx + s / 2f, cy + s / 2f, 8f * Ck.d, rim = Ck.AMBER)
        val n = 5
        val cell = s * 0.7f / n
        val l = cx - cell * n / 2f
        val tp = cy - cell * n / 2f + s * 0.06f
        val frame = floor(t * 10f).toInt()
        for (j in 0 until n) for (i in 0 until n) {
            val lit = Hh.hash(i * 7 + j * 13 + frame * 31) > 0.45f
            Ck.fill.color = if (lit) Ck.alpha(Ck.AMBER, 0.85f) else 0x22FFFFFF
            Hh.r.set(l + i * cell + cell * 0.12f, tp + j * cell + cell * 0.12f, l + (i + 1) * cell - cell * 0.12f, tp + (j + 1) * cell - cell * 0.12f)
            c.drawRoundRect(Hh.r, cell * 0.15f, cell * 0.15f, Ck.fill)
        }
        Ck.label(c, "DSP", cx, cy - s / 2f + s * 0.08f, s * 0.1f, Ck.AMBER)
    } else {
        EmuKit.chip(c, cx, cy, s * 0.62f, Ck.TEAL, "DSP", u)
        // A shortcut arc around the chip.
        Ck.stroke.color = Ck.alpha(Ck.TEAL, 0.8f)
        Ck.stroke.strokeWidth = 2f * Ck.d
        Hh.r.set(cx - s * 0.55f, cy - s * 0.62f, cx + s * 0.55f, cy + s * 0.1f)
        c.drawArc(Hh.r, 200f, 140f, false, Ck.stroke)
        Ck.arrowHead(c, cx + s * 0.5f, cy - s * 0.38f, 4f * Ck.d, 50f, Ck.TEAL)
    }
    // Sound out.
    val wl = w * 0.46f
    Hh.waveform(c, wl, cy, w * 0.84f, h * 0.15f, t, 0.8f, 0.18f, Ck.TEAL)
    Hh.speaker(c, w * 0.9f, cy, h * 0.13f, 1f, t)
    // The phone's CPU.
    val load = if (after) 0.78f + 0.05f * sin(t * 4f) else 0.22f + 0.03f * sin(t * 4f)
    val color = if (after) Ck.AMBER else Ck.GREEN
    val my = h * 0.82f
    GfxIcons.chip(c, w * 0.12f, my, 12f * Ck.d, color, gpu = false)
    GfxIcons.meter(c, w * 0.12f + 13f * Ck.d, my - 3f * Ck.d, w * 0.75f, 6f * Ck.d, load, color)
}

/** Emulation speed that dips below full speed now and then, as a share (0.75..1). */
private fun dippingSpeed(t: Float): Float {
    val p = Ck.frac(t / 4f)
    return 1f - 0.27f * Ck.window(p, 0.3f, 0.8f, 0.12f)
}

/** The speed tag and the small console that play the sound, for the audio timing previews. */
private fun speedHeader(c: Canvas, w: Float, h: Float, t: Float, speed: Float) {
    val s = min(h * 0.74f, w * 0.38f / 0.9f)
    val cx = w * 0.035f + s * 0.45f
    Hh.console(c, cx, h * 0.5f, s)
    Hh.world(c, Hh.top, t)
    Hh.touch(c, Hh.bottom, t)
    val slow = speed < 0.97f
    Ck.tag(c, "${(speed * 100f).toInt()}%", w * 0.66f, h * 0.17f, 11f * Ck.d, if (slow) Ck.AMBER else Ck.GREEN)
}

/**
 * Audio stretching: when emulation drops below full speed the sound runs out; without stretching it breaks
 * into gaps with clicks, with stretching it is drawn out to fill the time and stays continuous.
 */
internal val n3dsAudioStretchDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val speed = dippingSpeed(t)
    speedHeader(c, w, h, t, speed)
    val slow = speed < 0.97f
    Hh.waveform(
        c, w * 0.42f, h * 0.55f, w * 0.95f, h * 0.2f, t, 0.8f, if (after && slow) 0.2f * (1f / speed) else 0.2f,
        Ck.TEAL, gaps = !after && slow
    )
}

/**
 * Realtime audio: emulation slows to 73%. Off, the sound slows with the game (longer, deeper waves); on, it
 * keeps playing at full speed and pitch.
 */
internal val n3dsRealtimeAudioDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val speed = dippingSpeed(t)
    speedHeader(c, w, h, t, speed)
    val wave = if (after) 0.16f else 0.16f / speed
    Hh.waveform(c, w * 0.42f, h * 0.55f, w * 0.95f, h * 0.2f, t, 0.8f, wave, if (after || speed > 0.97f) Ck.TEAL else Ck.AMBER, scroll = if (after) 1f else speed)
}

/**
 * Output volume: the game's sound goes through the emulated volume before the phone's own; at 25% the wave
 * and the sound coming out are small, at 100% full.
 */
internal val n3dsVolumeDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val level = if (after) 1f else 0.25f
    val s = min(h * 0.6f, w * 0.27f / 0.9f)
    val cx = w * 0.03f + s * 0.45f
    Hh.console(c, cx, h * 0.42f, s)
    Hh.world(c, Hh.top, t)
    Hh.touch(c, Hh.bottom, t)
    Hh.waveform(c, w * 0.34f, h * 0.42f, w * 0.78f, h * 0.17f, t, 0.9f * level, 0.2f, Ck.TEAL)
    Hh.speaker(c, w * 0.85f, h * 0.42f, h * 0.15f, 0.34f + 0.66f * level, t)
    // The slider.
    val l = w * 0.2f
    val r = w * 0.8f
    val y = h * 0.86f
    Ck.stroke.color = 0x33FFFFFF
    Ck.stroke.strokeWidth = 4f * Ck.d
    c.drawLine(l, y, r, y, Ck.stroke)
    val kx = l + (r - l) * level
    Ck.stroke.color = Ck.TEAL
    c.drawLine(l, y, kx, y, Ck.stroke)
    Ck.glow(c, kx, y, 6f * Ck.d, Ck.TEAL, 0.7f)
    Ck.fill.color = Ck.WHITE
    c.drawCircle(kx, y, 6f * Ck.d, Ck.fill)
    Ck.tag(c, if (after) "100%" else "25%", min(kx, r - 14f * Ck.d), y - 15f * Ck.d, 10f * Ck.d, Ck.TEAL)
}

/** A pinwheel on the touch screen: the game's blowing action. */
private fun pinwheel(c: Canvas, x: Float, y: Float, s: Float, ang: Float) {
    Ck.stroke.color = 0xFF9AA6B8.toInt()
    Ck.stroke.strokeWidth = max(1.2f, s * 0.08f)
    c.drawLine(x, y, x, y + s * 1.3f, Ck.stroke)
    val colors = intArrayOf(Ck.TEAL, Ck.AMBER, 0xFFFF6B6B.toInt(), Ck.BLUE)
    for (k in 0 until 4) {
        val a = ang + k * PI.toFloat() / 2f
        Ck.path.reset()
        Ck.path.moveTo(x, y)
        Ck.path.lineTo(x + kotlin.math.cos(a) * s, y + sin(a) * s)
        Ck.path.lineTo(x + kotlin.math.cos(a + 0.9f) * s * 0.55f, y + sin(a + 0.9f) * s * 0.55f)
        Ck.path.close()
        Ck.fill.color = colors[k]
        c.drawPath(Ck.path, Ck.fill)
    }
    Ck.fill.color = Ck.WHITE
    c.drawCircle(x, y, s * 0.1f, Ck.fill)
}

/**
 * Microphone input: a game asks you to blow into the mic to spin a pinwheel. None sends silence (it stays
 * still); Static Noise feeds generated noise that the game hears as blowing.
 */
internal val n3dsMicDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val s = h * 0.86f
    val cx = w * 0.3f
    Hh.console(c, cx, h / 2f, s)
    Hh.world(c, Hh.top, t, speed = 0.5f)
    val b = RectF(Hh.bottom)
    Ck.fill.color = Hh.PANEL
    c.drawRect(b, Ck.fill)
    val ang = if (after) t * 7f else 0.3f
    pinwheel(c, b.centerX(), b.top + b.height() * 0.4f, b.height() * 0.32f, ang)
    if (after) {
        // Breeze lines.
        Ck.stroke.color = Ck.alpha(Ck.INK, 0.5f)
        Ck.stroke.strokeWidth = Ck.d
        for (i in 0 until 3) {
            val p = Ck.frac(t * 1.5f + i / 3f)
            val yy = b.top + b.height() * (0.25f + 0.15f * i)
            val xx = b.left + b.width() * (0.05f + 0.25f * p)
            c.drawLine(xx, yy, xx + b.width() * 0.12f, yy, Ck.stroke)
        }
    }
    // The microphone source on the right, feeding the console's mic.
    val mx = w * 0.8f
    val my = h * 0.24f
    Hh.mic(c, mx, my, h * 0.18f, if (after) Ck.TEAL else Ck.MUTED)
    Hh.waveform(c, w * 0.62f, h * 0.62f, w * 0.96f, h * 0.13f, t, if (after) 0.9f else 0f, 0.2f, if (after) Ck.TEAL else Ck.MUTED, noise = after)
    val hx = Hh.micX(cx, s)
    val hy = Hh.micY(h / 2f, s)
    Ck.fill.color = Ck.alpha(if (after) Ck.TEAL else Ck.MUTED, 0.8f)
    c.drawCircle(hx, hy, 2f * Ck.d, Ck.fill)
    Hh.link(c, w * 0.62f, h * 0.62f, hx + 3f * Ck.d, hy, Ck.alpha(if (after) Ck.TEAL else Ck.MUTED, 0.5f))
    if (after) {
        for (j in 0 until 2) Hh.packet(c, w * 0.62f, h * 0.62f, hx + 3f * Ck.d, hy, Ck.frac(t * 0.9f + j / 2f), 2.6f * Ck.d, Ck.TEAL)
    }
}

/**
 * Virtual SD card: a card in the emulator's data folder is inserted into the 3DS and the game's extra data
 * comes from it; without it the slot is empty and that data is missing.
 */
internal val n3dsVirtualSdDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val s = h * 0.86f
    val cx = w * 0.62f
    Hh.console(c, cx, h / 2f, s)
    Hh.world(c, Hh.top, t)
    Hh.touch(c, Hh.bottom, t)
    // The slot on the console's left side.
    val k = s / 100f
    val slotX = cx - 45f * k
    val slotY = h / 2f + 22f * k
    Ck.fill.color = 0xFF0B1017.toInt()
    Hh.r.set(slotX - 1.5f * k, slotY - 6f * k, slotX + 1.5f * k, slotY + 6f * k)
    c.drawRect(Hh.r, Ck.fill)
    // The folder the card lives in, on the left.
    val fx = w * 0.15f
    val fy = h * 0.32f
    val fs = h * 0.26f
    Hh.folder(c, fx, fy, fs, Ck.alpha(Ck.AMBER, 0.85f))
    val p = Ck.frac(t / 4f)
    if (after) {
        val q = Ck.ease(p / 0.35f)
        val x = fx + (slotX - 10f * k - fx) * q
        val y = fy + (slotY - fy) * q
        Hh.sdCard(c, x, y, h * 0.2f, Ck.TEAL)
        if (q >= 1f) {
            // Saves and extra data flowing into the game.
            for (j in 0 until 3) {
                val pp = Ck.frac(t * 0.8f + j / 3f)
                Hh.packet(c, slotX, slotY, Hh.top.left + Hh.top.width() * 0.2f, Hh.top.centerY(), pp, 2.6f * Ck.d, Ck.TEAL)
            }
        }
    } else {
        Ck.stroke.color = Ck.alpha(Ck.MUTED, 0.7f)
        Ck.stroke.strokeWidth = 1.4f * Ck.d
        Ck.stroke.pathEffect = Ck.dashed()
        Hh.r.set(fx - h * 0.08f, h * 0.62f - h * 0.1f, fx + h * 0.08f, h * 0.62f + h * 0.1f)
        c.drawRoundRect(Hh.r, 3f * Ck.d, 3f * Ck.d, Ck.stroke)
        Ck.stroke.pathEffect = null
        Ck.ban(c, fx, h * 0.62f, 9f * Ck.d, Ck.RED)
        // The missing data: dimmed save tiles in the game.
        Ck.ban(c, Hh.top.right - Hh.top.height() * 0.18f, Hh.top.top + Hh.top.height() * 0.2f, Hh.top.height() * 0.13f, Ck.RED, 0.9f)
    }
}
