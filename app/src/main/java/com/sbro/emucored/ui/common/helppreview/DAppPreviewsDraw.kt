// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Canvas
import com.sbro.emucored.ui.common.helppreview.Dsk.frac
import com.sbro.emucored.ui.common.helppreview.Dsk.rr
import com.sbro.emucored.ui.common.helppreview.Dsk.rrStroke
import com.sbro.emucored.ui.common.helppreview.Dsk.smooth
import com.sbro.emucored.ui.common.helppreview.EmuKit.AMBER
import com.sbro.emucored.ui.common.helppreview.EmuKit.CORAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.GOLD
import com.sbro.emucored.ui.common.helppreview.EmuKit.INK
import com.sbro.emucored.ui.common.helppreview.EmuKit.MUTED
import com.sbro.emucored.ui.common.helppreview.EmuKit.TEAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.alpha
import com.sbro.emucored.ui.common.helppreview.EmuKit.ease
import com.sbro.emucored.ui.common.helppreview.EmuKit.sideX
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.sin

/*
 * EmuCoreD app options: the 3DS frame limit, target frame rate and rewind (drawn on the two 3DS
 * screens), the theme manager and the library cover style.
 */

/** A dark overlay, for fading a looping animation in and out. */
private fun dapFade(c: Canvas, w: Float, h: Float, a: Float) {
    if (a <= 0f) return
    Dsk.fill.color = alpha(0xFF000000.toInt(), a.coerceIn(0f, 1f))
    c.drawRect(0f, 0f, w, h, Dsk.fill)
}

/** A four-point sparkle: "picked automatically". */
private fun dapSparkle(c: Canvas, x: Float, y: Float, s: Float, color: Int, t: Float) {
    EmuKit.glow(c, x, y, s * 0.3f, alpha(color, 0.5f), 0.8f + 0.2f * sin(t * 3f))
    Dsk.path.reset()
    Dsk.path.moveTo(x, y - s * 0.5f)
    Dsk.path.quadTo(x, y, x + s * 0.5f, y)
    Dsk.path.quadTo(x, y, x, y + s * 0.5f)
    Dsk.path.quadTo(x, y, x - s * 0.5f, y)
    Dsk.path.quadTo(x, y, x, y - s * 0.5f)
    Dsk.fill.color = color
    c.drawPath(Dsk.path, Dsk.fill)
}

// ---- Frame limit (3DS) -------------------------------------------------------------------------------

/**
 * Off: the 3DS game runs as fast as the device allows, far faster than intended. On: it is held to the
 * console's 60 frames per second.
 */
internal val dapFrameLimit = PreviewDrawer { c, w, h, t, on, scene, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    Dsk.screens3ds(c, w, h, scene, if (on) t else t * 2.6f, u, topY = u * 6f, topH = u * 62f)
    val cx = sideX(w, on)
    if (on) {
        Dsk.fps(c, cx, u * 85f, 60, u, 9f)
    } else {
        EmuKit.readout(c, cx + u * 5f, u * 85f, EmuKit.num(154 + (4f * sin(t * 5f)).toInt()), "FPS", AMBER, u, 9f)
        EmuKit.fastForward(c, cx - u * 24f, u * 85f, u * 3.2f, AMBER)
    }
}

// ---- Target frame rate (3DS) -------------------------------------------------------------------------

/**
 * Auto: the core reports its own rate and the game runs at it. A manual value sets the emulation rate
 * instead: at 50 Hz the game runs slower; at 60 Hz it matches a 3DS. The right side switches between them.
 */
internal val dapTargetFps = PreviewDrawer { c, w, h, t, manual, scene, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val loop = 6f
    val n = floor(t / loop)
    val p = t - n * loop
    // Game time: 50 Hz for the first half of each loop, 60 Hz for the second.
    val st = if (!manual) t else n * loop * (50f + 60f) / 120f + if (p < 3f) p * 50f / 60f else 2.5f + (p - 3f)
    Dsk.screens3ds(c, w, h, scene, st, u, topY = u * 6f, topH = u * 62f)
    if (!manual) {
        EmuKit.readout(c, w * 0.5f + u * 5f, u * 85f, "60", "Hz", TEAL, u, 9f)
        dapSparkle(c, w * 0.5f - u * 18f, u * 85f, u * 10f, GOLD, t)
    } else {
        val fifty = p < 3f
        // Both manual values; the one set now is lit.
        for (k in 0..1) {
            val x = w * 0.5f + (k - 0.5f) * u * 46f
            val active = (k == 0) == fifty
            val color = if (k == 0) AMBER else TEAL
            if (active) EmuKit.readout(c, x, u * 85f, if (k == 0) "50" else "60", "Hz", color, u, 9f)
            else EmuKit.readout(c, x, u * 85f, if (k == 0) "50" else "60", "Hz", alpha(MUTED, 0.6f), u, 7f)
        }
    }
    dapFade(c, w, h, if (manual) max(1f - p / 0.2f, (p - (loop - 0.2f)) / 0.2f) else 0f)
}

// ---- Rewind (3DS) ------------------------------------------------------------------------------------

private val SNAPS = floatArrayOf(0.6f, 1.2f, 1.8f, 2.4f, 3.0f, 3.6f)

/**
 * On: while the game plays, a full snapshot is saved every few seconds (the markers on the timeline).
 * Holding rewind steps back through them, and the game runs backwards. Off: nothing is saved, so holding
 * rewind does nothing and the game carries on.
 */
internal val dapRewind = PreviewDrawer { c, w, h, t, on, scene, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val loop = 6.4f
    val p = t % loop
    val holdFrom = 3.6f
    val holdTo = 5.4f
    val holding = p in holdFrom..holdTo
    // Game time: forward, then (on) back through the snapshots, then forward again.
    val gt = when {
        !on -> p
        p < holdFrom -> p
        p < holdTo -> {
            val step = ((p - holdFrom) / 0.36f).toInt().coerceIn(0, 4)
            SNAPS[SNAPS.size - 1 - step]
        }
        else -> SNAPS[1] + (p - holdTo)
    }
    Dsk.screens3ds(c, w, h, scene, gt, u, topY = u * 4f, topH = u * 56f)
    // Timeline.
    val tl = w * 0.2f
    val tr = w * 0.95f
    val ty = u * 82f
    val span = 4.4f
    fun xAt(g: Float) = tl + (tr - tl) * (g / span).coerceIn(0f, 1f)
    rr(c, tl, ty - u * 1.4f, tr, ty + u * 1.4f, u * 1.4f, Dsk.PANEL)
    rr(c, tl, ty - u * 1.4f, xAt(gt), ty + u * 1.4f, u * 1.4f, alpha(if (on && holding) AMBER else TEAL, 0.8f))
    if (on) {
        val savedUpTo = if (p < holdFrom) p else holdFrom
        for (s in SNAPS) {
            if (s > savedUpTo + 0.001f) continue
            val x = xAt(s)
            val fresh = 1f - smooth(0f, 0.3f, savedUpTo - s)
            if (fresh > 0.02f) EmuKit.glow(c, x, ty, u * 3f, TEAL, fresh)
            rr(c, x - u * 2.2f, ty - u * 4.2f, x + u * 2.2f, ty + u * 4.2f, u * 0.9f, 0xFF0B121B.toInt())
            rrStroke(c, x - u * 2.2f, ty - u * 4.2f, x + u * 2.2f, ty + u * 4.2f, u * 0.9f, TEAL, u * 0.5f)
        }
    }
    // Playhead.
    val hx = xAt(gt)
    Dsk.dot(c, hx, ty, u * 2.4f, INK)
    // The rewind control: two back-pointing triangles in a round button.
    val bx = w * 0.09f
    val press = if (holding) 1f else 0f
    EmuKit.glow(c, bx, ty, u * 6f, if (on) AMBER else CORAL, 0.3f + press * 0.9f)
    Dsk.dot(c, bx, ty, u * 7f, Dsk.mix(0xFF22324A.toInt(), 0xFF3A4E6A.toInt(), press))
    for (k in 0..1) {
        val x0 = bx + u * 3.4f - k * u * 3.6f
        Dsk.path.reset()
        Dsk.path.moveTo(x0, ty - u * 3f)
        Dsk.path.lineTo(x0 - u * 3.6f, ty)
        Dsk.path.lineTo(x0, ty + u * 3f)
        Dsk.path.close()
        Dsk.fill.color = INK
        c.drawPath(Dsk.path, Dsk.fill)
    }
    if (!on && holding) EmuKit.badge(c, bx + u * 7f, ty - u * 7f, u * 3.6f, ok = false, u = u)
    dapFade(c, w, h, max(1f - p / 0.18f, (p - (loop - 0.18f)) / 0.18f))
}

// ---- Theme manager -----------------------------------------------------------------------------------

/** Preset palettes from the theme manager: primary, second accent, background, surface, surface variant. */
private val THEMES = arrayOf(
    intArrayOf(0xFF36A9FF.toInt(), 0xFF4DD8DA.toInt(), 0xFF061018.toInt(), 0xFF0D1B25.toInt(), 0xFF183242.toInt()),
    intArrayOf(0xFF73D998.toInt(), 0xFFA8C96F.toInt(), 0xFF07110C.toInt(), 0xFF101D15.toInt(), 0xFF203629.toInt()),
    intArrayOf(0xFFFF7B72.toInt(), 0xFFFFB86B.toInt(), 0xFF160B11.toInt(), 0xFF24131B.toInt(), 0xFF3A202C.toInt()),
    intArrayOf(0xFF4F7DFF.toInt(), 0xFF4CD7A0.toInt(), 0xFF080A10.toInt(), 0xFF12151D.toInt(), 0xFF202532.toInt())
)
/** Corner roundness each preset is shown with, as a share of the largest. */
private val THEME_CORNERS = floatArrayOf(0.55f, 1f, 0.3f, 0.75f)
private const val THEME_PERIOD = 2.6f

/** The palette blended between the current and the next preset at time [t]; writes into [out]. */
private fun themeAt(t: Float, out: IntArray): Float {
    val n = THEMES.size
    val i = floor(t / THEME_PERIOD).toInt().mod(n)
    val j = (i + 1) % n
    val k = ease(smooth(0.72f, 1f, frac(t / THEME_PERIOD)))
    for (c in 0 until 5) out[c] = Dsk.mix(THEMES[i][c], THEMES[j][c], k)
    return THEME_CORNERS[i] + (THEME_CORNERS[j] - THEME_CORNERS[i]) * k
}

private val THEME_NOW = IntArray(5)

/**
 * Left, the editor: preset chips (the picked one ringed), the colour roles and the corner shape. Right,
 * the live preview of the app: the same colours and corners, changing as the editor changes them.
 */
internal val dapThemeManager = PreviewDrawer { c, w, h, t, preview, _, _ ->
    val u = h / 100f
    val corner = themeAt(t, THEME_NOW)
    val primary = THEME_NOW[0]
    val accent = THEME_NOW[1]
    val bg = THEME_NOW[2]
    val surface = THEME_NOW[3]
    val variant = THEME_NOW[4]
    val sel = floor(t / THEME_PERIOD).toInt().mod(THEMES.size)
    if (!preview) {
        EmuKit.backdrop(c, w, h)
        EmuKit.card(c, u * 4f, u * 4f, w - u * 4f, h - u * 4f, u)
        // Presets.
        for (i in THEMES.indices) {
            val x = w * 0.5f + (i - 1.5f) * u * 17f
            val y = u * 17f
            Dsk.dot(c, x, y, u * 5.5f, THEMES[i][2])
            Dsk.dot(c, x - u * 1.4f, y - u * 1.4f, u * 3.6f, THEMES[i][0])
            Dsk.dot(c, x + u * 2.2f, y + u * 2.2f, u * 2.2f, THEMES[i][1])
            if (i == sel) {
                Dsk.stroke.color = INK
                Dsk.stroke.strokeWidth = u * 0.8f
                c.drawCircle(x, y, u * 7.8f, Dsk.stroke)
            }
        }
        // Tap on the next preset just before it is picked.
        val p = frac(t / THEME_PERIOD)
        if (p > 0.55f) {
            val nx = w * 0.5f + ((sel + 1) % THEMES.size - 1.5f) * u * 17f
            AudioAppKit.dp = u * 0.6f
            AudioAppKit.finger(c, nx + u * 2f, u * 20f, u * 4f, smooth(0.62f, 0.9f, p))
        }
        // Colour roles.
        val roles = intArrayOf(primary, accent, surface, bg)
        for (i in 0 until 4) {
            val y = u * 35f + i * u * 12f
            rr(c, u * 12f, y - u * 4.2f, u * 20.4f, y + u * 4.2f, u * 1.6f, roles[i])
            rrStroke(c, u * 12f, y - u * 4.2f, u * 20.4f, y + u * 4.2f, u * 1.6f, 0x99FFFFFF.toInt(), u * 0.5f)
            rr(c, u * 25f, y - u * 1.6f, u * 25f + w * (0.22f + 0.06f * (i % 2)), y + u * 1.6f, u * 1.6f, alpha(INK, 0.5f))
            rr(c, w - u * 34f, y - u * 1.6f, w - u * 14f, y + u * 1.6f, u * 1.6f, alpha(MUTED, 0.45f))
        }
        // Corner shape slider.
        val sy = u * 86f
        val sl = u * 32f
        val sr = w - u * 14f
        Dsk.stroke.color = INK
        Dsk.stroke.strokeWidth = u * 0.8f
        Dsk.rect.set(u * 12f, sy - u * 4f, u * 20f, sy + u * 4f)
        c.drawRoundRect(Dsk.rect, u * 4f * corner, u * 4f * corner, Dsk.stroke)
        rr(c, sl, sy - u * 1.1f, sr, sy + u * 1.1f, u * 1.1f, Dsk.FAINT)
        val kx = sl + (sr - sl) * corner
        rr(c, sl, sy - u * 1.1f, kx, sy + u * 1.1f, u * 1.1f, primary)
        Dsk.dot(c, kx, sy, u * 3f, INK)
        return@PreviewDrawer
    }
    // The live preview: the app in the theme being built.
    Dsk.fill.color = bg
    c.drawRect(0f, 0f, w, h, Dsk.fill)
    val r = u * 7f * corner + u
    // Top bar.
    rr(c, u * 6f, u * 7f, u * 14f, u * 15f, u * 4f, primary)
    rr(c, u * 18f, u * 9.4f, u * 58f, u * 12.6f, u * 1.6f, alpha(0xFFFFFFFF.toInt(), 0.85f))
    rr(c, w - u * 20f, u * 7f, w - u * 6f, u * 15f, u * 4f, variant)
    // Section with game cards.
    rr(c, u * 6f, u * 22f, u * 34f, u * 25f, u * 1.5f, accent)
    val cw = (w - u * 12f - u * 8f * 3f) / 4f
    for (i in 0 until 4) {
        val l = u * 6f + i * (cw + u * 8f)
        rr(c, l, u * 30f, l + cw, u * 30f + cw * 1.15f, r, surface)
        AudioAppKit.cover(c, l + u * 1.5f, u * 31.5f, l + cw - u * 1.5f, u * 30f + cw * 0.9f, i * 3 + 1, max(r - u * 1.5f, u * 0.5f))
        rr(c, l + u * 2f, u * 30f + cw * 0.98f, l + cw * 0.75f, u * 30f + cw * 1.05f, u, alpha(0xFFFFFFFF.toInt(), 0.6f))
    }
    // A primary button and an outlined one.
    val by = u * 84f
    rr(c, u * 6f, by - u * 7f, w * 0.5f - u * 3f, by + u * 7f, r, primary)
    rr(c, u * 14f, by - u * 1.5f, w * 0.38f, by + u * 1.5f, u * 1.5f, alpha(0xFF0B121B.toInt(), 0.75f))
    rrStroke(c, w * 0.5f + u * 3f, by - u * 7f, w - u * 6f, by + u * 7f, r, accent, u * 0.8f)
    rr(c, w * 0.5f + u * 11f, by - u * 1.5f, w - u * 16f, by + u * 1.5f, u * 1.5f, alpha(accent, 0.85f))
}

// ---- Cover style -------------------------------------------------------------------------------------

/**
 * Off: no artwork is downloaded; every game is a plain tile with its title. Flat / 3D Box: the downloaded
 * front cover, or the boxed 3D render; the right side turns between the two.
 */
internal val dapCoverStyle = PreviewDrawer { c, w, h, t, art, _, _ ->
    val u = h / 100f
    AudioAppKit.backdrop(c, w, h, u * 0.6f)
    val tw = w * 0.22f
    val th = tw * 1.3f
    val loop = 4.4f
    val p = frac(t / loop)
    val m = ease(smooth(0.3f, 0.45f, p) * (1f - smooth(0.8f, 0.95f, p)))
    for (i in 0 until 3) {
        val cx = w * (0.22f + 0.28f * i)
        val top = h * 0.48f - th / 2f
        // Shadow.
        rr(c, cx - tw / 2f, top + th - u, cx + tw / 2f, top + th + u * 3f, u * 2f, 0x44000000)
        if (!art) {
            rr(c, cx - tw / 2f, top, cx + tw / 2f, top + th, tw * 0.07f, 0xFF1E2A3A.toInt())
            rrStroke(c, cx - tw / 2f, top, cx + tw / 2f, top + th, tw * 0.07f, 0xFF2E3C50.toInt(), u * 0.5f)
            rr(c, cx - tw * 0.32f, top + th * 0.44f, cx + tw * 0.32f, top + th * 0.49f, u, alpha(INK, 0.75f))
            rr(c, cx - tw * 0.22f, top + th * 0.55f, cx + tw * 0.22f, top + th * 0.59f, u, alpha(INK, 0.4f))
            continue
        }
        val depth = tw * 0.17f * m
        val l = cx - tw / 2f + depth / 2f
        if (depth > u * 0.3f) {
            // Spine of the box.
            Dsk.path.reset()
            Dsk.path.moveTo(l, top)
            Dsk.path.lineTo(l - depth, top + depth * 0.35f)
            Dsk.path.lineTo(l - depth, top + th - depth * 0.35f)
            Dsk.path.lineTo(l, top + th)
            Dsk.path.close()
            Dsk.fill.color = Dsk.mix(AudioAppKit.coverColor(i * 4 + 2), 0xFF000000.toInt(), 0.45f)
            c.drawPath(Dsk.path, Dsk.fill)
        }
        AudioAppKit.cover(c, l, top, l + tw - depth * 0.2f, top + th, i * 4 + 2, tw * (0.06f - 0.035f * m))
        if (m > 0.02f) {
            // Gloss across the box front.
            Dsk.path.reset()
            Dsk.path.moveTo(l, top)
            Dsk.path.lineTo(l + tw * 0.45f, top)
            Dsk.path.lineTo(l, top + th * 0.5f)
            Dsk.path.close()
            Dsk.fill.color = alpha(0x22FFFFFF, m)
            c.drawPath(Dsk.path, Dsk.fill)
        }
    }
    if (art) {
        // Which of the two is showing: a small toggle under the shelf.
        val y = u * 92f
        for (k in 0..1) {
            val x = w * 0.5f + (k - 0.5f) * u * 8f
            Dsk.dot(c, x, y, u * 1.6f, if ((k == 1) == (m > 0.5f)) TEAL else 0x44FFFFFF)
        }
    }
}
