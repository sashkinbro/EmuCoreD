// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Canvas
import android.graphics.DashPathEffect
import android.graphics.Paint
import android.graphics.RectF
import com.sbro.emucored.ui.common.helppreview.EmuKit.AMBER
import com.sbro.emucored.ui.common.helppreview.EmuKit.CORAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.GREEN
import com.sbro.emucored.ui.common.helppreview.EmuKit.INK
import com.sbro.emucored.ui.common.helppreview.EmuKit.MUTED
import com.sbro.emucored.ui.common.helppreview.EmuKit.TEAL
import com.sbro.emucored.ui.common.helppreview.EmuKit.alpha
import com.sbro.emucored.ui.common.helppreview.EmuKit.sideX
import com.sbro.emucored.ui.common.helppreview.RetroKit.frac
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin

// Pixel-picture previews: how the finished console image is scaled, coloured, blended and cropped, and the
// sprite and timing limits of the 8- and 16-bit consoles.

private val screenRect = RectF()

/** A short dark pill with a value and an optional unit, in the lower part of one side of a split. */
private fun sideReadout(c: Canvas, w: Float, h: Float, after: Boolean, value: String, unit: String?, color: Int) {
    val u = h / 100f
    EmuKit.readout(c, sideX(w, after), h - u * 11f, value, unit, color, u, 8f)
}

// ---------------------------------------------------------------------------------------------------
// Video filter: the finished picture enlarged with sharp blocks or blended pixels.
// ---------------------------------------------------------------------------------------------------

/** Nearest keeps every console pixel a crisp square; linear blends neighbours into a soft picture. */
internal val retroVideoFilter = PreviewDrawer { c, w, h, t, after, _, _ ->
    val f = RetroKit.frame("vf", 112, 63)
    RetroKit.platformer(f, t, RetroLooks.SNES, cam = t * 14f, heroX = 30)
    RetroKit.fill(c, f, w, h, if (after) RetroKit.smooth else RetroKit.nearest)
}

// ---------------------------------------------------------------------------------------------------
// Game Boy palette and Game Boy Color colour correction: the handheld screen in its bezel.
// ---------------------------------------------------------------------------------------------------

/** The handheld screen with its bezel, and the four shades of [shades] beside it on both sides. */
private fun handheld(c: Canvas, w: Float, h: Float, f: PixelFrame, swatches: IntArray?) {
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    RetroKit.fit(screenRect, w, h, 10f / 9f, 0.8f)
    RetroKit.bezel(c, screenRect, u)
    f.drawTo(c, screenRect)
    if (swatches == null) return
    val s = u * 9f
    val gap = u * 2.4f
    val total = s * 4 + gap * 3
    val leftX = (screenRect.left - u * 5f) / 2f
    val rightX = w - leftX
    for (cx in floatArrayOf(leftX, rightX)) {
        for (i in 0 until 4) {
            val top = h / 2f - total / 2f + i * (s + gap)
            EmuKit.rect.set(cx - s / 2f, top, cx + s / 2f, top + s)
            EmuKit.fill.style = Paint.Style.FILL
            EmuKit.fill.color = swatches[i]
            c.drawRoundRect(EmuKit.rect, u * 1.4f, u * 1.4f, EmuKit.fill)
            EmuKit.stroke.color = 0x40FFFFFF
            EmuKit.stroke.strokeWidth = u * 0.4f
            c.drawRoundRect(EmuKit.rect, u * 1.4f, u * 1.4f, EmuKit.stroke)
        }
    }
}

/** Game Boy palette: the same four-shade picture in the green DMG shades or the teal Game Boy Light glow. */
internal val retroPalette = PreviewDrawer { c, w, h, t, after, _, _ ->
    val shades = if (after) RetroLooks.LIGHT else RetroLooks.DMG
    val f = RetroKit.frame(if (after) "palL" else "palD", 100, 90)
    RetroKit.platformer(f, t, RetroLooks.gb(shades), cam = t * 14f, heroX = 22, banded = false)
    handheld(c, w, h, f, shades)
}

/** Colour correction: raw Game Boy Color RGB is harsh and neon; corrected, it has the handheld LCD's softer colours. */
internal val retroColorCorrection = PreviewDrawer { c, w, h, t, after, _, _ ->
    val f = RetroKit.frame("gbc", 100, 90)
    RetroKit.platformer(f, t, RetroLooks.GBC, cam = t * 14f, heroX = 22)
    if (after) {
        val o = RetroKit.frame("gbcC", 100, 90)
        for (i in o.px.indices) o.px[i] = RetroKit.gbcCorrect(f.px[i])
        handheld(c, w, h, o, null)
    } else {
        handheld(c, w, h, f, null)
    }
}

// ---------------------------------------------------------------------------------------------------
// SNES blur emulation: pseudo-transparency made of alternating columns.
// ---------------------------------------------------------------------------------------------------

/**
 * A waterfall drawn the SNES hi-res way, every other column water. Off, the stripes stay stripes and every
 * edge is razor sharp; on, neighbouring columns blend and the water turns into a see-through veil.
 */
internal val retroBlur = PreviewDrawer { c, w, h, t, after, _, _ ->
    val f = RetroKit.frame("blur", 128, 72)
    RetroKit.platformer(f, t, RetroLooks.SNES, cam = 0f, heroX = 18)
    val ground = f.h - 18
    val x0 = 72
    val x1 = 98
    val water = 0xFF9ED8F6.toInt()
    val foam = 0xFFF2FBFF.toInt()
    for (y in 0 until ground + 2) {
        for (x in x0 until x1) {
            if ((x + (if (y >= ground) 1 else 0)) % 2 != 0) continue
            val streak = frac((y - t * 46f) / 9f + (x % 4) * 0.27f)
            f.set(x, y, if (streak < 0.22f) foam else water)
        }
    }
    // Splash at the foot.
    for (i in 0 until 14) {
        val sx = x0 - 3 + (RetroKit.hash2(i, floor(t * 10f).toInt()) * (x1 - x0 + 6)).toInt()
        val sy = ground - 1 - (RetroKit.hash2(i + 40, floor(t * 10f).toInt()) * 4f).toInt()
        if ((sx + sy) % 2 == 0) f.set(sx, sy, foam)
    }
    if (after) {
        val o = RetroKit.frame("blurB", 128, 72)
        for (y in 0 until f.h) {
            val row = y * f.w
            for (x in 0 until f.w) {
                val a = f.px[row + x]
                val b = f.px[row + max(0, x - 1)]
                o.px[row + x] = (0xFF shl 24) or
                    (((((a shr 16) and 0xFF) + ((b shr 16) and 0xFF)) / 2) shl 16) or
                    (((((a shr 8) and 0xFF) + ((b shr 8) and 0xFF)) / 2) shl 8) or
                    (((a and 0xFF) + (b and 0xFF)) / 2)
            }
        }
        RetroKit.fill(c, o, w, h)
    } else {
        RetroKit.fill(c, f, w, h)
    }
}

// ---------------------------------------------------------------------------------------------------
// Sprite limits: NES (8 sprites a line) and SNES (34 sprite tiles a line).
// ---------------------------------------------------------------------------------------------------

/**
 * A crowd on one band of scanlines. Off, the line holds only [cap] hardware sprites, so the game rotates which
 * ones are drawn and the rest flicker away; on, all of them stay. A pill shows used / allowed per line.
 */
internal fun retroSpriteLimit(nes: Boolean) = PreviewDrawer { c, w, h, t, after, _, _ ->
    val look = if (nes) RetroLooks.NES else RetroLooks.SNES
    val fw = if (nes) 128 else 160
    val fh = if (nes) 72 else 90
    val f = RetroKit.frame(if (nes) "slN" else "slS", fw, fh)
    RetroKit.platformer(f, t, look, cam = t * 8f, heroX = 8, slimes = false, banded = !nes, heroT = 1.5f)
    val pal = RetroKit.heroPal(look)
    val ground = fh - 18
    val frame = floor(t * 20f).toInt()
    // Objects: slimes are two 8-pixel sprites wide; orbs are one.
    val slimes = if (nes) 5 else 9
    val orbs = if (nes) 0 else 18
    val n = slimes + orbs
    val tiles = 2 + slimes * 2 + orbs
    val cap = if (nes) 8 else 34
    // Rotate which objects are drawn first, as games do to spread the flicker.
    var used = 2
    val visible = BooleanArray(n)
    for (k in 0 until n) {
        val i = (k + frame * 3) % n
        val cost = if (i < slimes) 2 else 1
        if (after || used + cost <= cap) {
            visible[i] = true
            used += cost
        }
    }
    for (i in 0 until slimes) {
        if (!visible[i]) continue
        val span = fw - 30
        val x = 26 + ((i * span / slimes + t * 9f).toInt() % span)
        val sprite = if (frac(t * 2.5f + i * 0.3f) < 0.5f) Sprites.SLIME_A else Sprites.SLIME_B
        f.sprite(sprite, x, ground - 8, pal)
    }
    for (j in 0 until orbs) {
        val i = slimes + j
        if (!visible[i]) continue
        val x = 22 + ((j * 7.3f + t * 30f) % (fw - 26)).toInt()
        val y = ground - 9 - (abs(sin(t * 3f + j * 0.7f)) * 3f).toInt()
        f.sprite(Sprites.ORB, x, y, pal)
    }
    RetroKit.fill(c, f, w, h)
    // Mark the crowded scanlines at both edges.
    val u = h / 100f
    val bandTop = (ground - 9).toFloat() / fh * h
    val bandBottom = ground.toFloat() / fh * h
    EmuKit.fill.style = Paint.Style.FILL
    EmuKit.fill.color = alpha(if (after) GREEN else AMBER, 0.85f)
    c.drawRect(0f, bandTop, u * 1.2f, bandBottom, EmuKit.fill)
    c.drawRect(w - u * 1.2f, bandTop, w, bandBottom, EmuKit.fill)
    val value = if (after) EmuKit.num(tiles) else "${EmuKit.num(tiles)}/${EmuKit.num(cap)}"
    sideReadout(c, w, h, after, value, null, if (after) GREEN else AMBER)
}

// ---------------------------------------------------------------------------------------------------
// Overscan: the extra lines at the top and bottom of the SNES picture.
// ---------------------------------------------------------------------------------------------------

/**
 * Off, the TV-style picture ends at the usual crop; on, the hidden lines join it: a black band at the top
 * and a strip of leftover tiles at the bottom. Dashed lines show where the usual crop would cut.
 */
internal val retroOverscan = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val inner = RetroKit.frame("osI", 160, 84)
    RetroKit.platformer(inner, t, RetroLooks.SNES, cam = t * 16f, heroX = 36)
    val f = RetroKit.frame("osF", 160, 100)
    f.clear(0xFF000000.toInt())
    System.arraycopy(inner.px, 0, f.px, 8 * 160, inner.px.size)
    // Leftover tiles below the picture: a few rows of mismatched pattern.
    val seed = floor(t * 1.2f).toInt()
    for (y in 92 until 100) for (x in 0 until 160) {
        val tile = (x / 8) + seed * 3
        val hsh = RetroKit.hash2(tile, y / 4)
        val color = when {
            hsh < 0.35f -> 0xFF000000.toInt()
            hsh < 0.6f -> 0xFF2B5E9E.toInt()
            hsh < 0.8f -> 0xFF9A6A42.toInt()
            else -> 0xFFD88A3C.toInt()
        }
        f.px[y * 160 + x] = if (((x + y) and 3) == 0) RetroKit.scale(color, 0.6f) else color
    }
    RetroKit.fit(screenRect, w, h, 1.6f, 0.86f)
    EmuKit.fill.style = Paint.Style.FILL
    EmuKit.fill.color = 0xFF000000.toInt()
    c.drawRect(screenRect, EmuKit.fill)
    RetroKit.src.set(0, if (after) 0 else 8, 160, if (after) 100 else 92)
    c.drawBitmap(f.bitmap(), RetroKit.src, screenRect, RetroKit.nearest)
    if (after) {
        val y0 = screenRect.top + screenRect.height() * 8f / 100f
        val y1 = screenRect.top + screenRect.height() * 92f / 100f
        val s = EmuKit.stroke
        s.color = AMBER
        s.strokeWidth = u * 0.7f
        s.pathEffect = dash
        c.drawLine(screenRect.left, y0, screenRect.right, y0, s)
        c.drawLine(screenRect.left, y1, screenRect.right, y1, s)
        s.pathEffect = null
    }
    EmuKit.stroke.color = 0x40FFFFFF
    EmuKit.stroke.strokeWidth = u * 0.5f
    c.drawRect(screenRect, EmuKit.stroke)
}

private val dash = DashPathEffect(floatArrayOf(10f, 7f), 0f)

// ---------------------------------------------------------------------------------------------------
// Deinterlace: the 448-line SNES mode drawn as two alternating fields, or woven into one picture.
// ---------------------------------------------------------------------------------------------------

/** A title screen in interlaced hi-res: fine one-line detail everywhere. */
private fun interlacedTitle(f: PixelFrame, t: Float) {
    val w = f.w
    val h = f.h
    for (y in 0 until h) {
        val k = y.toFloat() / h
        f.rect(0, y, w, 1, RetroKit.mix(0xFF0B1630.toInt(), 0xFF27406E.toInt(), k))
    }
    // One-line stars drifting.
    for (i in 0 until 46) {
        val x = ((RetroKit.hash2(i, 3) * w + t * (6f + 10f * RetroKit.hash2(i, 5))) % w).toInt()
        val y = (RetroKit.hash2(i, 9) * h).toInt()
        f.set(x, y, if (i % 3 == 0) 0xFFFFE9A8.toInt() else 0xFFC9D8F0.toInt())
    }
    // A big gem emblem with one-line bands.
    val cx = w / 2
    val cy = (h * 0.4f).toInt()
    val r = (h * 0.28f).toInt()
    for (dy in -r..r) {
        val half = (r - abs(dy)) * 13 / 10
        val band = (dy + r + floor(t * 12f).toInt()) % 4
        val base = if (dy < 0) 0xFF46C08A.toInt() else 0xFF1F7A58.toInt()
        val color = if (band == 0) 0xFFB8F5DA.toInt() else base
        f.rect(cx - half, cy + dy, half * 2 + 1, 1, color)
        f.set(cx - half - 1, cy + dy, 0xFF0A2A20.toInt())
        f.set(cx + half + 1, cy + dy, 0xFF0A2A20.toInt())
    }
    // Rows of tiny glyph blocks under it, each one line thick.
    val rows = 3
    for (r2 in 0 until rows) {
        val y = (h * 0.76f).toInt() + r2 * 6
        var x = w / 2 - 40 + r2 * 6
        var i = 0
        while (x < w / 2 + 40 - r2 * 6) {
            val gw = 2 + (RetroKit.hash2(i, r2) * 4).toInt()
            for (gy in 0 until 3) if ((gy + i) % 2 == 0 || gy == 1) f.rect(x, y + gy, gw, 1, 0xFFE9EEF4.toInt())
            x += gw + 2
            i++
        }
    }
}

/**
 * Off, each frame shows only the odd or only the even lines (the other field fades), so fine detail
 * flickers and combs; on, both fields are woven into one stable picture.
 */
internal val retroDeinterlace = PreviewDrawer { c, w, h, t, after, _, _ ->
    val f = RetroKit.frame("di", 128, 144)
    interlacedTitle(f, t)
    if (!after) {
        val o = RetroKit.frame("diF", 128, 144)
        val field = floor(t * 12f).toInt() and 1
        for (y in 0 until f.h) {
            val dark = (y and 1) != field
            val row = y * f.w
            for (x in 0 until f.w) o.px[row + x] = if (dark) RetroKit.scale(f.px[row + x], 0.22f) else f.px[row + x]
        }
        RetroKit.fill(c, o, w, h)
    } else {
        RetroKit.fill(c, f, w, h)
    }
}

// ---------------------------------------------------------------------------------------------------
// SNES video signal: clean pixels, or the colour bleeding and dot crawl of analogue connections.
// ---------------------------------------------------------------------------------------------------

private val SIGNALS = arrayOf("RF", "Composite", "S-Video", "RGB")
private var yBuf = FloatArray(0)
private var iBuf = FloatArray(0)
private var qBuf = FloatArray(0)
private var tmp = FloatArray(0)

private fun boxBlur(src: FloatArray, out: FloatArray, n: Int, r: Int) {
    if (r <= 0) { System.arraycopy(src, 0, out, 0, n); return }
    for (x in 0 until n) {
        var s = 0f
        var k = 0
        for (dx in -r..r) {
            val xx = x + dx
            if (xx in 0 until n) { s += src[xx]; k++ }
        }
        out[x] = s / k
    }
}

/** Simulates an NTSC connection [mode] (0 RF, 1 composite, 2 S-Video, 3 RGB) from [src] into [dst]. */
private fun ntsc(src: PixelFrame, dst: PixelFrame, mode: Int, t: Float) {
    val w = src.w
    if (yBuf.size < w) { yBuf = FloatArray(w); iBuf = FloatArray(w); qBuf = FloatArray(w); tmp = FloatArray(w) }
    val lumaR = intArrayOf(1, 1, 0, 0)[mode]
    val chromaR = intArrayOf(4, 3, 2, 0)[mode]
    val crawl = floatArrayOf(0.16f, 0.11f, 0f, 0f)[mode]
    val noise = floatArrayOf(0.07f, 0.015f, 0f, 0f)[mode]
    val ghost = floatArrayOf(0.2f, 0f, 0f, 0f)[mode]
    val sat = floatArrayOf(0.82f, 0.95f, 1f, 1.04f)[mode]
    val frame = floor(t * 30f).toInt()
    for (y in 0 until src.h) {
        val row = y * w
        for (x in 0 until w) {
            val p = src.px[row + x]
            val r = ((p shr 16) and 0xFF) / 255f
            val g = ((p shr 8) and 0xFF) / 255f
            val b = (p and 0xFF) / 255f
            yBuf[x] = 0.299f * r + 0.587f * g + 0.114f * b
            iBuf[x] = 0.596f * r - 0.274f * g - 0.322f * b
            qBuf[x] = 0.211f * r - 0.523f * g + 0.312f * b
        }
        // Chroma edges leak into luma as a crawling dot pattern before the chroma is blurred.
        if (crawl > 0f) {
            for (x in 1 until w) {
                val edge = abs(iBuf[x] - iBuf[x - 1]) + abs(qBuf[x] - qBuf[x - 1])
                val phase = ((x + y + frame) % 3) * (2f * PI.toFloat() / 3f)
                tmp[x] = yBuf[x] + crawl * edge * 2.2f * cos(phase)
            }
            tmp[0] = yBuf[0]
            System.arraycopy(tmp, 0, yBuf, 0, w)
        }
        boxBlur(iBuf, tmp, w, chromaR); System.arraycopy(tmp, 0, iBuf, 0, w)
        boxBlur(qBuf, tmp, w, chromaR); System.arraycopy(tmp, 0, qBuf, 0, w)
        boxBlur(yBuf, tmp, w, lumaR)
        for (x in 0 until w) {
            var yy = tmp[x]
            if (ghost > 0f) yy = yy * (1f - ghost * 0.5f) + ghost * tmp[max(0, x - 5)]
            if (noise > 0f) yy += noise * (RetroKit.hash2(x + frame * 7, y + frame * 13) - 0.5f)
            val ii = iBuf[x] * sat
            val qq = qBuf[x] * sat
            val r = (yy + 0.956f * ii + 0.621f * qq).coerceIn(0f, 1f)
            val g = (yy - 0.272f * ii - 0.647f * qq).coerceIn(0f, 1f)
            val b = (yy - 1.106f * ii + 1.703f * qq).coerceIn(0f, 1f)
            dst.px[row + x] = (0xFF shl 24) or ((r * 255f).toInt() shl 16) or ((g * 255f).toInt() shl 8) or (b * 255f).toInt()
        }
    }
}

/**
 * Disabled: clean square pixels. NTSC: the picture as a TV received it, cycling RF, composite, S-Video and
 * RGB; a pill on that side names the connection on screen.
 */
internal val retroVideoSignal = PreviewDrawer { c, w, h, t, after, _, _ ->
    val f = RetroKit.frame("sig", 160, 90)
    RetroKit.platformer(f, t, RetroLooks.SNES, cam = t * 16f, heroX = 40)
    if (!after) {
        RetroKit.fill(c, f, w, h)
        return@PreviewDrawer
    }
    val mode = floor(t / 2.5f).toInt() % 4
    val o = RetroKit.frame("sigO", 160, 90)
    ntsc(f, o, mode, t)
    RetroKit.fill(c, o, w, h, RetroKit.smooth)
    GfxPost.scanlines(c, w, h, max(2f, h / 90f), if (mode == 3) 0.3f else 0.18f)
    val u = h / 100f
    EmuKit.readout(c, sideX(w, true), h - u * 11f, SIGNALS[mode], null, TEAL, u, 7f)
}

// ---------------------------------------------------------------------------------------------------
// Aspect ratio: the console picture in its own shape, or forced to fill a wide screen.
// ---------------------------------------------------------------------------------------------------

/**
 * Auto: the picture keeps the console's shape with bars beside it; the sun is a true circle. 16:9: the
 * same picture stretched to the screen; the sun (and the hero) turn wide, the guide ring becomes an oval.
 */
internal val retroAspect = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    c.drawColor(0xFF05070A.toInt())
    val f = RetroKit.frame("ar", 120, 90)
    RetroKit.platformer(f, t, RetroLooks.GBA, cam = t * 14f, heroX = 30)
    if (after) RetroKit.dst.set(0f, 0f, w, h) else RetroKit.dst.set((w - h * 4f / 3f) / 2f, 0f, (w + h * 4f / 3f) / 2f, h)
    f.drawTo(c, RetroKit.dst)
    // A guide ring around the sun shows its shape.
    val sx = RetroKit.dst.left + (f.w - 24 + 0.5f) / f.w * RetroKit.dst.width()
    val sy = (14 + 0.5f) / f.h * h
    val rx = 10f / f.w * RetroKit.dst.width()
    val ry = 10f / f.h * h
    EmuKit.rect.set(sx - rx, sy - ry, sx + rx, sy + ry)
    EmuKit.stroke.color = if (after) AMBER else TEAL
    EmuKit.stroke.strokeWidth = u * 0.8f
    EmuKit.stroke.pathEffect = dash
    c.drawOval(EmuKit.rect, EmuKit.stroke)
    EmuKit.stroke.pathEffect = null
}

// ---------------------------------------------------------------------------------------------------
// GBA frameskip: the picture refreshes only every few frames.
// ---------------------------------------------------------------------------------------------------

/** 0 skips nothing: smooth 60 fps. 3 shows one frame in four: the same scene steps along at 15 fps. */
internal val retroFrameskip = PreviewDrawer { c, w, h, t, after, _, _ ->
    val shown = if (after) floor(t * 15f) / 15f else t
    val f = RetroKit.frame(if (after) "fsB" else "fsA", 160, 90)
    RetroKit.platformer(f, shown, RetroLooks.GBA, cam = shown * 34f, heroX = 40)
    RetroKit.fill(c, f, w, h)
    sideReadout(c, w, h, after, if (after) "15" else "60", "fps", if (after) AMBER else GREEN)
}

// ---------------------------------------------------------------------------------------------------
// SNES hotfixes: an original game bug, kept or fixed.
// ---------------------------------------------------------------------------------------------------

private val GLITCH_TILE = intArrayOf(0xFFE0563A.toInt(), 0xFF46C08A.toInt(), 0xFFFFD24A.toInt(), 0xFF2F8FD8.toInt())

/**
 * The coin counter rolls 7, 8, 9... and at 10 the original game shows a garbage tile (the bug); with the
 * hotfix on, it reads 10. A badge marks the result.
 */
internal val retroHotfixes = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    val f = RetroKit.frame("hf", 128, 72)
    val look = RetroLooks.SNES
    RetroKit.platformer(f, t, look, cam = t * 14f, heroX = 30)
    val pal = RetroKit.heroPal(look)
    // HUD in the top-left: coin, then the count.
    val p = frac(t / 5f)
    val count = 7 + min(3, floor(p * 5f).toInt())
    f.sprite(Sprites.GEM[0], 4, 4, pal)
    val ink = 0xFFFFFFFF.toInt()
    val shadow = 0xFF1B1A26.toInt()
    if (count < 10) {
        RetroKit.digit(f, 0, 13, 5, ink, shadow)
        RetroKit.digit(f, count, 17, 5, ink, shadow)
    } else if (after) {
        RetroKit.digit(f, 1, 13, 5, ink, shadow)
        RetroKit.digit(f, 0, 17, 5, ink, shadow)
    } else {
        RetroKit.digit(f, 9, 13, 5, ink, shadow)
        // The wrong tile: a 4x6 block of stray colours that shimmers.
        val s = floor(t * 8f).toInt()
        for (yy in 0 until 6) for (xx in 0 until 5) {
            f.set(17 + xx, 4 + yy, GLITCH_TILE[((xx * 3 + yy * 5 + s) and 3)])
        }
    }
    RetroKit.fill(c, f, w, h)
    if (count == 10) {
        val bx = 27f / f.w * w + u * 5f
        val by = 7.5f / f.h * h
        EmuKit.badge(c, bx, by, u * 4.5f, after, u)
    }
}

// ---------------------------------------------------------------------------------------------------
// SNES VRAM blocking: tile writes that land outside vertical blank.
// ---------------------------------------------------------------------------------------------------

/** Ledge and ground tiles the hack writes while the screen is drawing. */
private val LATE_TILES = intArrayOf(3, 1, 9, 4, 14, 5, 6, 7, 11, 9, 17, 10, 2, 9, 12, 8)

/**
 * Top, the game screen; bottom, one video frame: a long drawing period and a short vertical blank, with tile
 * writes dropping onto it. Off, writes during drawing bounce off and those tiles stay missing; on, every
 * write lands and the picture is whole.
 */
internal val retroVramBlocking = PreviewDrawer { c, w, h, t, after, _, _ ->
    val u = h / 100f
    EmuKit.backdrop(c, w, h)
    val f = RetroKit.frame("vram", 160, 90)
    RetroKit.platformer(f, 0.6f, RetroLooks.SNES, cam = 0f, heroX = 22, slimes = false)
    if (!after) {
        for (k in 0 until LATE_TILES.size / 2) {
            val tx = LATE_TILES[k * 2] * 8
            val ty = LATE_TILES[k * 2 + 1] * 8
            for (yy in 0 until 8) for (xx in 0 until 8) {
                val hsh = RetroKit.hash2(tx + xx, ty + yy)
                f.set(tx + xx, ty + yy, if (hsh < 0.7f) 0xFF000000.toInt() else 0xFF2A3346.toInt())
            }
        }
    }
    RetroKit.fit(screenRect, w, h, 16f / 9f, 0.62f, cy = h * 0.36f)
    f.drawTo(c, screenRect)
    EmuKit.stroke.color = 0x40FFFFFF
    EmuKit.stroke.strokeWidth = u * 0.5f
    c.drawRect(screenRect, EmuKit.stroke)
    // The frame timeline.
    val l = w * 0.1f
    val r = w * 0.9f
    val ty = h * 0.84f
    val bh = u * 6f
    val vb = l + (r - l) * 0.82f
    EmuKit.fill.style = Paint.Style.FILL
    EmuKit.rect.set(l, ty - bh / 2f, vb - u * 0.5f, ty + bh / 2f)
    EmuKit.fill.color = 0xFF2A3A50.toInt()
    c.drawRoundRect(EmuKit.rect, u, u, EmuKit.fill)
    EmuKit.rect.set(vb + u * 0.5f, ty - bh / 2f, r, ty + bh / 2f)
    EmuKit.fill.color = alpha(TEAL, 0.85f)
    c.drawRoundRect(EmuKit.rect, u, u, EmuKit.fill)
    EmuKit.label(c, "VRAM", l, ty - bh - u * 3.5f, u * 6f, MUTED, Paint.Align.LEFT)
    // The beam sweeping the frame.
    val beam = l + (r - l) * frac(t * 0.45f)
    EmuKit.fill.color = INK
    c.drawRect(beam - u * 0.4f, ty - bh / 2f - u, beam + u * 0.4f, ty + bh / 2f + u, EmuKit.fill)
    // Writes drop in at fixed points of the frame.
    val writes = floatArrayOf(0.14f, 0.33f, 0.52f, 0.7f, 0.9f)
    for (at in writes) {
        val x = l + (r - l) * at
        val p = frac(t * 0.45f - at + 0.25f)
        if (p > 0.5f) continue
        val drop = (p / 0.25f).coerceAtMost(1f)
        val y = ty - u * 18f + drop * (u * 18f - bh / 2f - u * 2f)
        val inBlank = at > 0.82f
        val ok = after || inBlank
        val color = if (ok) GREEN else CORAL
        val fade = if (p > 0.25f) 1f - (p - 0.25f) / 0.25f else 1f
        EmuKit.fill.color = alpha(color, fade)
        if (drop < 1f) {
            EmuKit.rect.set(x - u * 1.8f, y - u * 1.8f, x + u * 1.8f, y + u * 1.8f)
            c.drawRoundRect(EmuKit.rect, u * 0.6f, u * 0.6f, EmuKit.fill)
        } else if (ok) {
            EmuKit.glow(c, x, ty, u * 1.6f, alpha(GREEN, fade))
        } else {
            val bounce = (p - 0.25f) / 0.25f
            EmuKit.badge(c, x, ty - bh - u * 3f - bounce * u * 4f, u * 2.8f, false, u)
        }
    }
}
