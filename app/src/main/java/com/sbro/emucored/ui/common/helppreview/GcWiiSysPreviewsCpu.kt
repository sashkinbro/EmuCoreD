// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import com.sbro.emucored.ui.common.helppreview.Dsk.CPU_C
import com.sbro.emucored.ui.common.helppreview.Dsk.GPU_C
import com.sbro.emucored.ui.common.helppreview.Dsk.PANEL
import com.sbro.emucored.ui.common.helppreview.Dsk.PANEL_HI
import com.sbro.emucored.ui.common.helppreview.Dsk.dashed
import com.sbro.emucored.ui.common.helppreview.Dsk.dot
import com.sbro.emucored.ui.common.helppreview.Dsk.frac
import com.sbro.emucored.ui.common.helppreview.Dsk.label
import com.sbro.emucored.ui.common.helppreview.Dsk.line
import com.sbro.emucored.ui.common.helppreview.Dsk.rr
import com.sbro.emucored.ui.common.helppreview.Dsk.rrStroke
import com.sbro.emucored.ui.common.helppreview.Dsk.smooth
import com.sbro.emucored.ui.common.helppreview.EmuKit.AMBER
import com.sbro.emucored.ui.common.helppreview.EmuKit.BLUE
import com.sbro.emucored.ui.common.helppreview.EmuKit.CORAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.GOLD
import com.sbro.emucored.ui.common.helppreview.EmuKit.GREEN
import com.sbro.emucored.ui.common.helppreview.EmuKit.INK
import com.sbro.emucored.ui.common.helppreview.EmuKit.MUTED
import com.sbro.emucored.ui.common.helppreview.EmuKit.TEAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.alpha
import com.sbro.emucored.ui.common.helppreview.EmuKit.ease
import com.sbro.emucored.ui.common.helppreview.EmuKit.hash
import com.sbro.emucored.ui.common.helppreview.EmuKit.sideX
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.floor
import kotlin.math.sin

/*
 * ECD CPU options: cache, fused multiply-add, NaNs, result flags, MMU, fastmem, CPU backend,
 * CPU clock, dual core and emulation speed. Diagrams sit on the dark technical backdrop; the options
 * that change how the game itself runs are drawn on the user's game scene.
 */

private val PLAIN = SceneOptions()

// ---- Accurate CPU cache ------------------------------------------------------------------------------

/**
 * Off: data from the CPU goes straight to RAM, around a cache that is not modelled (faded). On: every
 * write lands in a cache line first, and full lines are written back to RAM together; the game sees
 * the console's real cache behaviour, at a cost in speed.
 */
internal val dsyCpuCache = PreviewDrawer { c, w, h, t, on, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val y = h * 0.4f
    val cpuX = w * 0.12f
    val ramX = w * 0.87f
    val cx = w * 0.5f
    val cl = cx - u * 22f
    val cr = cx + u * 22f
    val ct = y - u * 14f
    val cb = y + u * 14f
    // The route: through the cache when it is modelled, over it when it is not.
    if (on) Dsk.setRoute(cpuX + u * 13f, y, cl, y) else Dsk.setRoute(cpuX + u * 13f, y, cl - u * 5f, y, cl - u * 5f, ct - u * 8f, cr + u * 5f, ct - u * 8f, cr + u * 5f, y, ramX - u * 16f, y)
    Dsk.lane(c, Dsk.routePath(), if (on) TEAL else MUTED, u)
    if (on) {
        Dsk.setRoute(cr, y, ramX - u * 16f, y)
        Dsk.lane(c, Dsk.routePath(), GREEN, u)
    }
    // The cache: two rows of four lines.
    EmuKit.card(c, cl, ct, cr, cb, u, if (on) alpha(TEAL, 0.7f) else 0x22FFFFFF)
    val p = frac(t / 3.2f)
    val filled = if (on) ((p - 0.06f) / 0.13f).toInt().coerceIn(0, 4) else 0
    val flushing = on && p > 0.66f
    val cw = (cr - cl - u * 7f) / 4f
    for (row in 0..1) for (col in 0..3) {
        val l = cl + u * 2f + col * (cw + u)
        val tp = ct + u * 3f + row * u * 12f
        val lit = when {
            !on -> 0f
            row == 0 && col < filled -> if (flushing) 1f - smooth(0.66f, 0.8f, p) else 1f
            row == 1 -> 0.35f
            else -> 0f
        }
        rr(c, l, tp, l + cw, tp + u * 9f, u * 1.2f, if (on) Dsk.mix(PANEL_HI, TEAL, lit) else alpha(PANEL_HI, 0.45f))
        if (lit > 0.6f) rr(c, l + u, tp + u * 1.2f, l + cw - u, tp + u * 2.4f, u * 0.6f, 0x55FFFFFF)
    }
    Dsk.tag(c, "L1", cx, cb + u * 7f, u * 5.5f, if (on) TEAL else MUTED)
    if (on) {
        // Four writes, one per line, then the full lines go to RAM in one burst.
        for (i in 0 until 4) {
            val k = (p - i * 0.13f) / 0.13f
            if (k in 0f..1f) {
                Dsk.setRoute(cpuX + u * 13f, y, cl + u * 2f + i * (cw + u) + cw / 2f, ct + u * 7.5f)
                Dsk.along(ease(k))
                EmuKit.glow(c, Dsk.point[0], Dsk.point[1], u * 1.6f, TEAL)
            }
        }
        val k = (p - 0.68f) / 0.2f
        if (k in 0f..1f) {
            Dsk.setRoute(cr, y, ramX - u * 16f, y)
            Dsk.along(ease(k))
            EmuKit.glow(c, Dsk.point[0], Dsk.point[1], u * 2.6f, GREEN)
        }
    } else {
        Dsk.setRoute(cpuX + u * 13f, y, cl - u * 5f, y, cl - u * 5f, ct - u * 8f, cr + u * 5f, ct - u * 8f, cr + u * 5f, y, ramX - u * 16f, y)
        for (i in 0 until 5) {
            Dsk.along(frac(t / 1.4f + i / 5f))
            EmuKit.glow(c, Dsk.point[0], Dsk.point[1], u * 1.5f, INK, 0.8f)
        }
    }
    EmuKit.chip(c, cpuX, y, u * 20f, TEAL, "CPU", u)
    val ramLit = if (on) Dsk.window(p, 0.84f, 0.88f, 0.92f, 1f) else 0.4f
    Dsk.ram(c, ramX, y, u * 28f, u * 16f, u, ramLit)
    Dsk.fps(c, w * 0.27f, h * 0.84f, if (on) 52 else 60, u)
    Dsk.meter(c, w * 0.48f, w * 0.76f, h * 0.84f, if (on) 0.8f + 0.03f * sin(t * 4f) else 0.46f + 0.03f * sin(t * 3f),
        if (on) AMBER else TEAL, u, if (on) "80%" else "46%")
    label(c, "CPU", w * 0.48f - u * 2f, h * 0.84f, u * 5f, MUTED, android.graphics.Paint.Align.RIGHT)
}

// ---- Accurate FMADDs --------------------------------------------------------------------------------

/**
 * The game computes a throw with fused multiply-adds. Off, the result is rounded twice (after the
 * multiply and after the add) and the tiny error grows step after step: the throw lands short of the
 * target. On, it is rounded once, as on the console, and the throw hits.
 */
internal val dsyFmadds = PreviewDrawer { c, w, h, t, on, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    // Formula card: a·b+c, then one or two rounding steps.
    val steps = if (on) 1 else 2
    val fx = u * 10f + Dsk.textWidth("a·b+c", u * 9f) + u * 6f
    EmuKit.card(c, u * 5f, u * 6f, fx + steps * u * 13f + u * 2f, u * 28f, u)
    label(c, "a·b+c", u * 10f, u * 17f, u * 9f, INK, android.graphics.Paint.Align.LEFT)
    for (i in 0 until steps) {
        val x = fx + i * u * 13f
        Dsk.arrowHead(c, x - u * 1.5f, u * 17f, u * 2.4f, MUTED)
        dot(c, x + u * 5f, u * 17f, u * 5f, if (on) alpha(TEAL, 0.22f) else alpha(AMBER, 0.22f))
        Dsk.stroke.strokeWidth = u * 0.6f
        Dsk.stroke.color = if (on) TEAL else AMBER
        c.drawCircle(x + u * 5f, u * 17f, u * 5f, Dsk.stroke)
        label(c, "≈", x + u * 5f, u * 17f, u * 7f, if (on) TEAL else AMBER)
    }
    Dsk.fps(c, w * 0.82f, u * 17f, if (on) 57 else 60, u, 8f)
    // The throw.
    val sx = w * 0.1f
    val sy = u * 88f
    val tx = w * 0.85f
    val ty = u * 80f
    val peak = u * 46f
    fun px(k: Float, err: Float) = sx + (tx - sx) * k - err * k * k * u * 16f
    fun py(k: Float, err: Float) = sy + (ty - sy) * k - 4f * peak * k * (1f - k) + err * k * k * u * 6f
    val err = if (on) 0f else 1f
    // The intended path, faint and dashed.
    var k0 = 0f
    while (k0 < 1f) {
        val k1 = k0 + 0.05f
        dashed(c, px(k0, 0f), py(k0, 0f), px(k1, 0f), py(k1, 0f), 0x40FFFFFF, u * 0.6f)
        k0 = k1
    }
    val p = frac(t / 2.6f)
    val k = ease((p / 0.7f).coerceIn(0f, 1f))
    // The flown path so far.
    Dsk.path.reset()
    Dsk.path.moveTo(px(0f, err), py(0f, err))
    var s = 0f
    while (s < k) {
        s = minOf(k, s + 0.02f)
        Dsk.path.lineTo(px(s, err), py(s, err))
    }
    Dsk.stroke.color = if (on) TEAL else AMBER
    Dsk.stroke.strokeWidth = u * 0.9f
    c.drawPath(Dsk.path, Dsk.stroke)
    // Target.
    val hit = on && p > 0.7f
    val burst = if (p > 0.7f) smooth(0.7f, 0.95f, p) else 0f
    Dsk.stroke.strokeWidth = u * 0.8f
    Dsk.stroke.color = if (hit) GREEN else alpha(INK, 0.55f)
    c.drawCircle(tx, ty, u * 5f, Dsk.stroke)
    c.drawCircle(tx, ty, u * 2f, Dsk.stroke)
    if (hit) {
        Dsk.stroke.color = alpha(GREEN, 1f - burst)
        c.drawCircle(tx, ty, u * (5f + burst * 7f), Dsk.stroke)
    }
    val bx = px(k, err)
    val by = py(k, err)
    EmuKit.glow(c, bx, by, u * 2.2f, if (on) TEAL else AMBER)
    if (!on && p > 0.7f) {
        // Missed: how far off the result drifted.
        dashed(c, bx + u * 3f, by, tx - u * 5.5f, ty, alpha(CORAL, 0.8f), u * 0.6f)
        EmuKit.badge(c, bx, by - u * 9f, u * 4f, ok = false, u = u)
    }
    if (hit) EmuKit.badge(c, tx, ty - u * 12f, u * 4f, ok = true, u = u)
}

// ---- Accurate NaNs -----------------------------------------------------------------------------------

private val NAN_VALUES = Array(13) { "0.${(12 - it).toString().padStart(2, '0')}" }

/**
 * A value in the game's physics becomes NaN for a moment. On, the console's NaN rules are kept, the
 * game's own check catches it and the ball rolls on. Off, the check misses it: the ball's position is
 * garbage and it glitches out of the level.
 */
internal val dsyNans = PreviewDrawer { c, w, h, t, on, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val loop = 4f
    val p = frac(t / loop)
    val nanAt = 0.42f
    val isNan = p in nanAt..(nanAt + 0.16f)
    // The value readout.
    val value = when {
        p < nanAt -> NAN_VALUES[(p / nanAt * 12f).toInt().coerceIn(0, 12)]
        isNan -> "NaN"
        on -> "0.00"
        else -> "NaN"
    }
    val col = when {
        p < nanAt -> INK
        isNan -> AMBER
        on -> GREEN
        else -> CORAL
    }
    EmuKit.readout(c, w * 0.5f, u * 16f, value, null, col, u, 10f)
    // Floor and the bouncing ball.
    val floorY = u * 80f
    val x0 = w * 0.08f
    val x1 = w * 0.92f
    line(c, x0, floorY, x1, floorY, alpha(INK, 0.35f), u * 0.8f)
    var gx = x0 + u * 4f
    while (gx < x1) {
        line(c, gx, floorY + u * 1f, gx - u * 3f, floorY + u * 5f, alpha(INK, 0.12f), u * 0.5f)
        gx += u * 6f
    }
    val k = (p / 0.92f).coerceIn(0f, 1f)
    val bx = x0 + u * 8f + (x1 - x0 - u * 16f) * k
    val by = floorY - u * 6f - abs(sin(k * PI.toFloat() * 3f)) * u * 34f
    val gone = !on && p > nanAt
    if (!gone) {
        EmuKit.glow(c, bx, by, u * 6f, TEAL)
        Dsk.dot(c, bx - u * 1.8f, by - u * 1.8f, u * 1.6f, 0x66FFFFFF)
        if (isNan) {
            // Caught: a short amber flash where the game reset the value.
            val f = (p - nanAt) / 0.16f
            Dsk.stroke.color = alpha(AMBER, 1f - f)
            Dsk.stroke.strokeWidth = u * 0.8f
            c.drawCircle(bx, by, u * (7f + f * 9f), Dsk.stroke)
        }
    } else {
        // Garbage position: the ball flickers to random spots and is lost.
        val f = (p - nanAt) / (1f - nanAt)
        if (f < 0.35f) {
            val seed = floor(t * 14f).toInt()
            for (i in 0 until 3) {
                val gxp = x0 + (x1 - x0) * hash(seed * 3 + i)
                val gyp = u * 30f + u * 45f * hash(seed * 7 + i + 11)
                EmuKit.glow(c, gxp, gyp, u * (2f + 3f * hash(seed + i)), alpha(CORAL, 0.9f), 0.8f)
            }
        }
    }
    if (p > nanAt + 0.16f) {
        val a = smooth(nanAt + 0.16f, nanAt + 0.24f, p)
        if (a > 0.05f) EmuKit.badge(c, w * 0.5f, u * 46f, u * 5f * a, ok = on, u = u)
    }
}

// ---- FPRF ------------------------------------------------------------------------------------------

private val FPRF_VALUES = arrayOf("+2.5", "−1.0", "0.0")
private val FPRF_FLAGS = arrayOf("<", ">", "=", "?")
private val FPRF_MATCH = intArrayOf(1, 0, 2)
private val FPRF_SLOT = FloatArray(3)

/**
 * Each result sets one of the flags <, >, = (or ? for NaN), and the game branches on it. On, the right
 * flag lights and the game takes the right branch. Off, the flags are left clear, so the game takes
 * the "=" branch every time and only the zero result happens to be right.
 */
internal val dsyFprf = PreviewDrawer { c, w, h, t, on, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val period = 1.6f
    val i = floor(t / period).toInt().mod(3)
    val p = frac(t / period)
    val y = u * 26f
    // The result.
    EmuKit.readout(c, w * 0.15f, y, FPRF_VALUES[i], null, INK, u, 9f)
    Dsk.arrowHead(c, w * 0.31f, y, u * 2.6f, MUTED)
    line(c, w * 0.25f, y, w * 0.29f, y, MUTED, u * 0.6f)
    // The flags.
    val fl = w * 0.5f - u * 28f
    EmuKit.card(c, fl, y - u * 10f, fl + u * 56f, y + u * 10f, u)
    val lit = if (on) FPRF_MATCH[i] else -1
    val slotX = FPRF_SLOT
    for (f in 0 until 4) {
        val x = fl + u * 8f + f * u * 13.3f
        if (f < 3) slotX[f] = w * 0.5f + (f - 1) * u * 26f
        val on2 = f == lit && p > 0.12f
        if (on2) EmuKit.glow(c, x, y, u * 5.2f, TEAL)
        else {
            dot(c, x, y, u * 5.2f, PANEL_HI)
            Dsk.stroke.color = alpha(MUTED, 0.6f)
            Dsk.stroke.strokeWidth = u * 0.4f
            c.drawCircle(x, y, u * 5.2f, Dsk.stroke)
        }
        label(c, FPRF_FLAGS[f], x, y, u * 7f, if (on2) 0xFF0B121B.toInt() else MUTED)
    }
    Dsk.fps(c, w * 0.85f, y, if (on) 58 else 60, u, 8f)
    // The game's branches: one slot per flag.
    val slotY = u * 78f
    val taken = if (on) FPRF_MATCH[i] else 2
    val right = taken == FPRF_MATCH[i]
    for (f in 0 until 3) {
        val x = slotX[f]
        line(c, w * 0.5f, y + u * 9f, x, slotY - u * 8f, alpha(INK, if (f == taken) 0.5f else 0.15f), u * 0.6f)
        val col = if (f == taken && p > 0.55f) (if (right) GREEN else CORAL) else MUTED
        rr(c, x - u * 8f, slotY - u * 7f, x + u * 8f, slotY + u * 7f, u * 2.5f, alpha(PANEL, 0.95f))
        rrStroke(c, x - u * 8f, slotY - u * 7f, x + u * 8f, slotY + u * 7f, u * 2.5f, alpha(col, 0.9f), u * 0.6f)
        label(c, FPRF_FLAGS[f], x, slotY, u * 7f, col)
    }
    // The packet takes the branch.
    val k = ((p - 0.15f) / 0.4f).coerceIn(0f, 1f)
    if (p > 0.15f && p < 0.62f) {
        Dsk.setRoute(w * 0.5f, y + u * 9f, slotX[taken], slotY - u * 7f)
        Dsk.along(ease(k))
        EmuKit.glow(c, Dsk.point[0], Dsk.point[1], u * 1.8f, INK)
    }
    if (p > 0.55f) {
        val a = smooth(0.55f, 0.65f, p)
        EmuKit.badge(c, slotX[taken] + u * 11f, slotY - u * 8f, u * 3.6f * a + 0.01f, ok = right, u = u)
    }
}

// ---- MMU -------------------------------------------------------------------------------------------

private val MMU_COLORS = intArrayOf(TEAL, AMBER, BLUE, GREEN)
private val MMU_PHYS = intArrayOf(2, 0, 3, 1)
private val MMU_TAGS = arrayOf("0", "1", "2", "3")

/**
 * The game maps its virtual pages (left) to physical memory (right) in its own order. On, the MMU
 * translates each access to the page it really means (matching colours). Off, the address is used as
 * it is: the access lands on the wrong page.
 */
internal val dsyMmu = PreviewDrawer { c, w, h, t, on, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val lx = w * 0.15f
    val rx = w * 0.85f
    val mx = w * 0.5f
    val my = u * 44f
    fun rowY(i: Int) = u * (14f + i * 20f)
    val active = floor(t / 1.1f).toInt().mod(4)
    val p = frac(t / 1.1f)
    // Lines first.
    for (i in 0 until 4) {
        val target = if (on) MMU_PHYS.indexOf(i) else i
        val a = if (i == active) 0.6f else 0.14f
        if (on) {
            line(c, lx + u * 9f, rowY(i), mx - u * 9f, my, alpha(MMU_COLORS[i], a), u * 0.6f)
            line(c, mx + u * 9f, my, rx - u * 9f, rowY(target), alpha(MMU_COLORS[i], a), u * 0.6f)
        } else {
            line(c, lx + u * 9f, rowY(i), rx - u * 9f, rowY(target), alpha(MMU_COLORS[i], a), u * 0.6f)
        }
    }
    EmuKit.chip(c, mx, my, u * 17f, if (on) TEAL else MUTED, "MMU", u, if (on) 1f else 0.15f)
    for (i in 0 until 4) {
        val y = rowY(i)
        rr(c, lx - u * 9f, y - u * 6.5f, lx + u * 9f, y + u * 6.5f, u * 2f, alpha(MMU_COLORS[i], 0.85f))
        label(c, MMU_TAGS[i], lx, y, u * 6f, 0xFF0B121B.toInt())
        val phys = MMU_COLORS[MMU_PHYS[i]]
        rr(c, rx - u * 9f, y - u * 6.5f, rx + u * 9f, y + u * 6.5f, u * 2f, alpha(phys, 0.85f))
    }
    // The access.
    val target = if (on) MMU_PHYS.indexOf(active) else active
    if (on) Dsk.setRoute(lx + u * 9f, rowY(active), mx - u * 9f, my, mx + u * 9f, my, rx - u * 9f, rowY(target))
    else Dsk.setRoute(lx + u * 9f, rowY(active), rx - u * 9f, rowY(target))
    val k = (p / 0.6f).coerceIn(0f, 1f)
    if (p < 0.6f) {
        Dsk.along(ease(k))
        EmuKit.glow(c, Dsk.point[0], Dsk.point[1], u * 2f, MMU_COLORS[active])
    } else {
        val right = MMU_COLORS[MMU_PHYS[target]] == MMU_COLORS[active]
        val a = smooth(0.6f, 0.7f, p)
        EmuKit.badge(c, rx + u * 13f, rowY(target), u * 3.6f * a + 0.01f, ok = right, u = u)
    }
    Dsk.fps(c, mx, u * 88f, if (on) 51 else 60, u, 8f)
}

// ---- Fastmem ---------------------------------------------------------------------------------------

/**
 * Off: every memory access from the CPU detours through a slow software handler (the gear) before it
 * reaches RAM. On: accesses go straight to the host memory that mirrors the console's RAM.
 */
internal val dsyFastmem = PreviewDrawer { c, w, h, t, on, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val y = h * 0.36f
    val cpuX = w * 0.15f
    val ramX = w * 0.85f
    if (on) {
        Dsk.setRoute(cpuX + u * 13f, y, ramX - u * 16f, y)
    } else {
        Dsk.setRoute(cpuX + u * 13f, y, w * 0.36f, y, w * 0.36f, u * 66f, w * 0.64f, u * 66f, w * 0.64f, y, ramX - u * 16f, y)
    }
    Dsk.lane(c, Dsk.routePath(), if (on) TEAL else AMBER, u)
    if (!on) {
        EmuKit.card(c, w * 0.5f - u * 12f, u * 54f, w * 0.5f + u * 12f, u * 78f, u, alpha(AMBER, 0.6f))
        EmuKit.gear(c, w * 0.5f, u * 66f, u * 7.5f, AMBER, t * 0.5f)
    }
    val packets = if (on) 6 else 3
    val period = if (on) 0.9f else 2.8f
    for (k in 0 until packets) {
        val p = frac(t / period + k / packets.toFloat())
        val d = if (on) p else when {
            p < 0.35f -> p / 0.35f * 0.5f
            p < 0.65f -> 0.5f
            else -> 0.5f + (p - 0.65f) / 0.35f * 0.5f
        }
        Dsk.along(d)
        EmuKit.glow(c, Dsk.point[0], Dsk.point[1], u * 1.7f, if (on) TEAL else AMBER)
    }
    EmuKit.chip(c, cpuX, y, u * 22f, TEAL, "CPU", u)
    Dsk.ram(c, ramX, y, u * 30f, u * 18f, u, if (on) 0.7f else 0.3f)
    Dsk.fps(c, w * 0.5f, u * 89f, if (on) 60 else 41, u, 9f)
}

// ---- CPU backend -----------------------------------------------------------------------------------

/**
 * Interpreter vs JIT on the game scene. The interpreter decodes one instruction at a time (the cursor
 * steps line by line beside a turning gear) and the game crawls; the JIT turns the whole block into
 * native ARM64 code once (one lit block and a bolt) and the game runs at full speed.
 */
internal val dsyCpuBackend = PreviewDrawer { c, w, h, t, jit, scene, _ ->
    val u = h / 100f
    val st = if (jit) t else t * 0.24f + 0.04f * sin(t * 5.3f)
    scene.draw(c, w, h, st, PLAIN)
    val cx = sideX(w, jit)
    val cy = u * 28f
    EmuKit.card(c, cx - u * 26f, cy - u * 15f, cx + u * 26f, cy + u * 15f, u)
    val cl = cx - u * 21f
    val cr = cx + u * 3f
    for (i in 0 until 4) {
        val ry = cy - u * 9f + i * u * 6f
        val len = (cr - cl) * (0.55f + 0.45f * hash(i + 3))
        if (jit) {
            continue
        }
        val cur = floor(t * 2.2f).toInt().mod(4) == i
        rr(c, cl, ry - u * 1.6f, cl + len, ry + u * 1.6f, u * 1.6f, if (cur) AMBER else alpha(INK, 0.28f))
        if (cur) Dsk.arrowHead(c, cl - u * 1.2f, ry, u * 2.2f, AMBER)
    }
    if (jit) {
        val pulse = 0.75f + 0.25f * sin(t * 6f)
        rr(c, cl, cy - u * 11f, cr, cy + u * 10.5f, u * 2.5f, alpha(TEAL, 0.25f + 0.2f * pulse))
        rrStroke(c, cl, cy - u * 11f, cr, cy + u * 10.5f, u * 2.5f, TEAL, u * 0.6f)
        label(c, "ARM64", (cl + cr) / 2f, cy, u * 5.5f, INK)
        Dsk.bolt(c, cx + u * 14f, cy, u * 14f, alpha(GOLD, pulse))
    } else {
        EmuKit.gear(c, cx + u * 14f, cy, u * 6.5f, AMBER, t * 0.15f)
    }
    Dsk.fps(c, cx, cy + u * 24f, if (jit) 60 else 14, u, 8.5f)
}

// ---- CPU clock -------------------------------------------------------------------------------------

/**
 * The emulated CPU clock. Lower, the game's own logic cannot keep up in busy moments: it drops frames
 * and stutters. Higher, the game keeps its full frame rate (and the chip works harder).
 */
internal val dsyCpuClock = PreviewDrawer { c, w, h, t, more, scene, _ ->
    val u = h / 100f
    val st = if (more) t else floor(t * 16f) / 16f * 0.8f
    scene.draw(c, w, h, st, PLAIN)
    val cx = sideX(w, more)
    val cy = u * 24f
    EmuKit.card(c, cx - u * 25f, cy - u * 11f, cx + u * 25f, cy + u * 11f, u)
    val heat = if (more) 0.85f + 0.15f * sin(t * 7f) else 0.35f
    EmuKit.glow(c, cx - u * 13f, cy, u * 5f, if (more) AMBER else TEAL, heat)
    EmuKit.chip(c, cx - u * 13f, cy, u * 12f, if (more) AMBER else TEAL, "CPU", u)
    label(c, if (more) "150%" else "50%", cx + u * 10f, cy, u * 9f, if (more) AMBER else TEAL)
    Dsk.fps(c, cx, cy + u * 21f, if (more) 60 else (33 + (3 * sin(t * 3f)).toInt()), u, 8.5f)
}

// ---- Dual core -------------------------------------------------------------------------------------

/**
 * Two host cores over time. Off, the emulated CPU and GPU work run one after the other on core 1, so
 * each frame takes longer than the display allows and the game misses frames. On, the GPU work runs
 * on core 2 beside the next frame's CPU work and every frame is ready in time.
 */
internal val dsyDualCore = PreviewDrawer { c, w, h, t, on, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val x0 = u * 24f
    val x1 = w - u * 6f
    val laneH = u * 15f
    val y1 = u * 36f
    val y2 = u * 60f
    Dsk.coreLane(c, x0, x1, y1, laneH, "1", u)
    Dsk.coreLane(c, x0, x1, y2, laneH, "2", u, if (on) 1f else 0.2f)
    val span = 3.4f
    val now = t * 1.1f
    fun xAt(time: Float) = x1 - (now - time) / span * (x1 - x0)
    // Display refreshes: ticks along the top.
    var v = floor(now - span)
    while (v <= now) {
        val x = xAt(v)
        if (x >= x0) dashed(c, x, y1 - laneH * 0.75f, x, y2 + laneH * 0.6f, 0x1FFFFFFF, u * 0.45f)
        v += 1f
    }
    val period = if (on) 1f else 1.45f
    var k = floor((now - span) / period) - 1f
    while (k * period <= now) {
        val s = k * period
        if (on) {
            Dsk.work(c, x0, xAt(now), xAt(s), xAt(s + 0.78f), y1, laneH, CPU_C, "CPU", u)
            Dsk.work(c, x0, xAt(now), xAt(s + 0.82f), xAt(s + 1.42f), y2, laneH, GPU_C, "GPU", u)
        } else {
            Dsk.work(c, x0, xAt(now), xAt(s), xAt(s + 0.78f), y1, laneH, CPU_C, "CPU", u)
            Dsk.work(c, x0, xAt(now), xAt(s + 0.82f), xAt(s + 1.42f), y1, laneH, GPU_C, "GPU", u)
        }
        k += 1f
    }
    // Each display refresh: a green dot when a new frame was ready for it, a hollow coral ring when not.
    val dy = y1 - laneH * 0.95f
    var r = floor(now - span) + 1f
    while (r <= now) {
        val x = xAt(r)
        if (x >= x0 + u * 2f) {
            // The frame finished in (r - 1, r]?
            val n = floor((r - 1.42f) / period)
            val done = n * period + 1.42f
            val ready = done > r - 1f && done <= r
            if (ready) EmuKit.glow(c, x, dy, u * 2f, GREEN)
            else {
                EmuKit.glow(c, x, dy, u * 1.2f, alpha(CORAL, 0.5f), 0.6f)
                Dsk.stroke.color = CORAL
                Dsk.stroke.strokeWidth = u * 0.9f
                c.drawCircle(x, dy, u * 2.2f, Dsk.stroke)
            }
        }
        r += 1f
    }
    // The present moment.
    line(c, x1, y1 - laneH * 0.8f, x1, y2 + laneH * 0.8f, alpha(INK, 0.5f), u * 0.5f)
    Dsk.fps(c, w * 0.5f, u * 84f, if (on) 60 else 41, u, 9f)
}

// ---- Emulation speed -------------------------------------------------------------------------------

/** Emulation speed: the whole game, music included, runs slower or faster than normal. */
internal val dsySpeed = PreviewDrawer { c, w, h, t, more, scene, _ ->
    val u = h / 100f
    val k = if (more) 2f else 0.5f
    scene.draw(c, w, h, t * k, PLAIN)
    val cx = sideX(w, more)
    val cy = u * 25f
    EmuKit.card(c, cx - u * 25f, cy - u * 13f, cx + u * 25f, cy + u * 13f, u)
    if (more) EmuKit.fastForward(c, cx - u * 15f, cy - u * 4.5f, u * 3.4f, AMBER)
    else AudioAppKit.play(c, cx - u * 15f, cy - u * 4.5f, u * 8f, TEAL)
    label(c, if (more) "2.0×" else "0.5×", cx + u * 7f, cy - u * 4.5f, u * 9f, if (more) AMBER else TEAL)
    // The music plays at the same pace: drawn as its waveform.
    Dsk.wave(c, cx - u * 21f, cx + u * 21f, cy + u * 6.5f, u * 3.5f, t * k, alpha(if (more) AMBER else TEAL, 0.9f), u * 0.7f,
        span = 0.8f, freq = k, timeScale = 1.5f)
}
