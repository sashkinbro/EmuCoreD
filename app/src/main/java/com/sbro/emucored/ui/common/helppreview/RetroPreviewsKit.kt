// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Rect
import android.graphics.RectF
import kotlin.math.PI
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.roundToInt
import kotlin.math.sin

/**
 * A console-resolution framebuffer. Retro scenes draw real pixels into it, and it is then scaled onto the
 * panel, so every picture has the blocky look of the console it stands for.
 */
internal class PixelFrame(val w: Int, val h: Int) {
    val px = IntArray(w * h)
    private val bmp: Bitmap = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)

    fun clear(color: Int) = px.fill(color)

    fun set(x: Int, y: Int, color: Int) {
        if (x in 0 until w && y in 0 until h) px[y * w + x] = color
    }

    fun get(x: Int, y: Int): Int = px[y.coerceIn(0, h - 1) * w + x.coerceIn(0, w - 1)]

    fun rect(x: Int, y: Int, rw: Int, rh: Int, color: Int) {
        val x0 = max(0, x)
        val y0 = max(0, y)
        val x1 = min(w, x + rw)
        val y1 = min(h, y + rh)
        for (yy in y0 until y1) {
            val row = yy * w
            for (xx in x0 until x1) px[row + xx] = color
        }
    }

    /** Draws [s] with its top-left at (x, y); index 0 is transparent, the others look up [pal]. */
    fun sprite(s: PixelSprite, x: Int, y: Int, pal: IntArray, flip: Boolean = false) {
        for (sy in 0 until s.h) {
            val yy = y + sy
            if (yy !in 0 until h) continue
            for (sx in 0 until s.w) {
                val i = s.at(if (flip) s.w - 1 - sx else sx, sy)
                if (i == 0) continue
                val xx = x + sx
                if (xx in 0 until w) px[yy * w + xx] = pal[i]
            }
        }
    }

    /** Copies another frame of the same size. */
    fun copyFrom(o: PixelFrame) = System.arraycopy(o.px, 0, px, 0, min(px.size, o.px.size))

    fun bitmap(): Bitmap {
        bmp.setPixels(px, 0, w, 0, 0, w, h)
        return bmp
    }

    /** Uploads the pixels and draws them into [dst]: sharp blocks with [RetroKit.nearest], blended with [RetroKit.smooth]. */
    fun drawTo(c: Canvas, dst: RectF, paint: Paint = RetroKit.nearest) {
        RetroKit.src.set(0, 0, w, h)
        c.drawBitmap(bitmap(), RetroKit.src, dst, paint)
    }
}

/**
 * Pixel art written as text rows: '.' is transparent, '1'-'9' and 'a'-'f' are palette indices 1-15.
 */
internal class PixelSprite(vararg rows: String) {
    val w = rows.maxOf { it.length }
    val h = rows.size
    private val data = ByteArray(w * h).also { d ->
        rows.forEachIndexed { y, row ->
            row.forEachIndexed { x, ch ->
                d[y * w + x] = when (ch) {
                    in '1'..'9' -> (ch - '0').toByte()
                    in 'a'..'f' -> (ch - 'a' + 10).toByte()
                    else -> 0
                }
            }
        }
    }

    fun at(x: Int, y: Int): Int = data[y * w + x].toInt()
}

/** Colour roles of the retro scenes; a look maps every role to the colour one console shows for it. */
internal object Role {
    const val SKY_TOP = 0
    const val SKY_LOW = 1
    const val CLOUD = 2
    const val CLOUD_SHADE = 3
    const val HILL = 4
    const val HILL_LIGHT = 5
    const val GRASS = 6
    const val GRASS_DARK = 7
    const val DIRT = 8
    const val DIRT_DARK = 9
    const val BRICK = 10
    const val BRICK_DARK = 11
    const val BRICK_LIGHT = 12
    const val OUTLINE = 13
    const val SKIN = 14
    const val CLOTH = 15
    const val CLOTH_DARK = 16
    const val HAT = 17
    const val WHITE = 18
    const val SLIME = 19
    const val SLIME_DARK = 20
    const val COIN = 21
    const val COIN_DARK = 22
    const val SUN = 23
    const val COUNT = 24
}

/** Console looks for the same little platform scene. */
internal object RetroLooks {
    private fun look(vararg colors: Long) = IntArray(Role.COUNT) { colors[it].toInt() }

    /** NES: a few flat colours from the console's fixed palette, no gradients. */
    val NES = look(
        0xFF6888FC, 0xFF6888FC, 0xFFFCFCFC, 0xFFA4E4FC, 0xFF00A844, 0xFF58D854,
        0xFF58D854, 0xFF00A844, 0xFF887000, 0xFF503000, 0xFFBCBCBC, 0xFF7C7C7C, 0xFFFCFCFC,
        0xFF000000, 0xFFFCD8A8, 0xFF0078F8, 0xFF000088, 0xFFFCA044, 0xFFFCFCFC,
        0xFFF83800, 0xFFA81000, 0xFF00E8D8, 0xFF008888, 0xFFFCE0A8
    )

    /** SNES: richer shading and a banded gradient sky, the kind a game paints line by line. */
    val SNES = look(
        0xFF2B5E9E, 0xFFF4C58A, 0xFFF8F4EC, 0xFFC9D3E6, 0xFF3F7F5A, 0xFF5FA474,
        0xFF6CC24A, 0xFF3E8A35, 0xFF8A6244, 0xFF5A3D28, 0xFF8A93A6, 0xFF4E5566, 0xFFC2C9D6,
        0xFF1B1A26, 0xFFF6C9A4, 0xFF3B7FD0, 0xFF1E2E5C, 0xFFF2A03A, 0xFFFFFFFF,
        0xFFE0704A, 0xFF9A3A28, 0xFF6FE8F0, 0xFF2A86B0, 0xFFFFE9A8
    )

    /** GBA: bright and clean, made for an unlit handheld screen. */
    val GBA = look(
        0xFF58A8F8, 0xFFB8E8F8, 0xFFFFFFFF, 0xFFC8E0F0, 0xFF48A860, 0xFF78D088,
        0xFF70D040, 0xFF389828, 0xFFA87850, 0xFF684830, 0xFF98A0B8, 0xFF586078, 0xFFD0D8E8,
        0xFF202030, 0xFFF8D0B0, 0xFF3880E0, 0xFF203070, 0xFFF8A830, 0xFFFFFFFF,
        0xFFF07848, 0xFFA84028, 0xFF70F0F8, 0xFF2890C0, 0xFFFFF0B0
    )

    /** Game Boy Color raw RGB: the full-strength colours games were tuned to, before the LCD softened them. */
    val GBC = look(
        0xFF00A0FF, 0xFF70E0FF, 0xFFFFFFFF, 0xFFA0D8FF, 0xFF00C040, 0xFF60F070,
        0xFF40F000, 0xFF00A800, 0xFFB86818, 0xFF683808, 0xFFA0A0C0, 0xFF505070, 0xFFE0E0FF,
        0xFF000000, 0xFFFFC890, 0xFF0060FF, 0xFF001880, 0xFFFFA000, 0xFFFFFFFF,
        0xFFFF5000, 0xFFA02000, 0xFF00FFFF, 0xFF0080C0, 0xFFFFFF80
    )

    /** Which of the Game Boy's four shades (0 lightest) each role uses. */
    private val GB_SHADE = intArrayOf(
        0, 0, 0, 1, 1, 0,
        2, 3, 1, 2, 1, 3, 0,
        3, 0, 2, 3, 1, 0,
        1, 3, 1, 2, 1
    )

    fun gb(shades: IntArray) = IntArray(Role.COUNT) { shades[GB_SHADE[it]] }

    /** The monochrome palettes of the Game Boy palette option, lightest first. */
    val DMG = intArrayOf(0xFF9BBC0F.toInt(), 0xFF8BAC0F.toInt(), 0xFF306230.toInt(), 0xFF0F380F.toInt())
    val GREY = intArrayOf(0xFFF4F4F4.toInt(), 0xFFAAAAAA.toInt(), 0xFF555555.toInt(), 0xFF111111.toInt())
    val POCKET = intArrayOf(0xFFC4CFA1.toInt(), 0xFF8B956D.toInt(), 0xFF4D533C.toInt(), 0xFF1F1F1F.toInt())
    val LIGHT = intArrayOf(0xFF4FE3C4.toInt(), 0xFF2BAE95.toInt(), 0xFF137363.toInt(), 0xFF06332B.toInt())
}

/** The sprites of the retro scenes. Index meanings: see [RetroScene]. */
internal object Sprites {
    /** The hero: a small wanderer in a pointed-ear hood, cloak and scarf. */
    val HERO_A = PixelSprite(
        "..1.....1...",
        ".141...141..",
        ".1441.1441..",
        ".144414441..",
        "14444444441.",
        "14412222221.",
        "14412212121.",
        "14412222221.",
        ".1466666661.",
        ".1333336331.",
        "12333333321.",
        ".1333333331.",
        "..1661.161..",
        "..111..111.."
    )
    val HERO_B = PixelSprite(
        "..1.....1...",
        ".141...141..",
        ".1441.1441..",
        ".144414441..",
        "14444444441.",
        "14412222221.",
        "14412212121.",
        "14412222221.",
        ".1466666661.",
        ".1333336331.",
        ".1233333321.",
        ".1333333331.",
        "...16661....",
        "...11111...."
    )
    val SLIME_A = PixelSprite(
        "....1111....",
        "..11777711..",
        ".1777777771.",
        ".1751751771.",
        "177777777771",
        "178777777871",
        "188888888881",
        ".1111111111."
    )
    val SLIME_B = PixelSprite(
        "............",
        "............",
        "...111111...",
        ".1177777711.",
        "1751751777 1".replace(' ', '7'),
        "177777777871",
        "188888888881",
        ".1111111111."
    )
    /** A crystal, plain and with its glint moved, for a twinkle. */
    val GEM = arrayOf(
        PixelSprite("..11..", ".1591.", "155991", "199991", "1999a1", ".19a1.", ".1aa1.", "..11.."),
        PixelSprite("..11..", ".1991.", "195991", "199591", "1999a1", ".19a1.", ".1aa1.", "..11..")
    )
    val CLOUD = PixelSprite(
        ".....bbbb.......",
        "...bbbbbbbbbb...",
        ".bbbbbbbbbbbbbb.",
        "bbbbbbbbbbbbbbbb",
        "cbbbbbbbbbbbbbbc",
        ".cccccccccccccc."
    )

    /** A round shot or orb, one 8x8 hardware sprite. */
    val ORB = PixelSprite(
        "..1111..",
        ".159991.",
        "15599991",
        "19999991",
        "199999a1",
        "19999aa1",
        ".1aaaa1.",
        "..1111.."
    )

    /** A hover racer seen from behind, for the Mode 7 track. */
    val RACER = PixelSprite(
        "....111111....",
        "...14444441...",
        "..1455555541..",
        ".144444444441.",
        "13333333333331",
        "13636363636331",
        "11111111111111",
        ".1a1......1a1."
    )
}

/** Paints, helpers and the platform scene shared by the retro previews. */
internal object RetroKit {
    val nearest = Paint().apply { isFilterBitmap = false; isAntiAlias = false }
    val smooth = Paint(Paint.FILTER_BITMAP_FLAG or Paint.ANTI_ALIAS_FLAG)
    val layer = Paint(Paint.FILTER_BITMAP_FLAG)
    val src = Rect()
    val dst = RectF()
    val rect = RectF()

    private val frames = HashMap<String, PixelFrame>()

    /** A reusable frame per [key] and size. */
    fun frame(key: String, w: Int, h: Int): PixelFrame {
        val k = "$key:$w:$h"
        return frames.getOrPut(k) { PixelFrame(w, h) }
    }

    fun frac(v: Float) = v - floor(v)
    fun mix(a: Int, b: Int, f: Float) = MiniScene.mix(a, b, f)

    /** Integer hash in 0..1 for two coordinates. */
    fun hash2(x: Int, y: Int): Float {
        var n = x * 374761393 + y * 668265263
        n = (n xor (n ushr 13)) * 1274126177
        return ((n xor (n ushr 16)) and 0xFFFF) / 65535f
    }

    /** Fills the whole panel with [f], stretched to it. */
    fun fill(c: Canvas, f: PixelFrame, w: Float, h: Float, paint: Paint = nearest) {
        dst.set(0f, 0f, w, h)
        f.drawTo(c, dst, paint)
    }

    /** Sprite palettes taken from a look. */
    fun heroPal(look: IntArray, out: IntArray = IntArray(16)): IntArray {
        out[1] = look[Role.OUTLINE]; out[2] = look[Role.SKIN]; out[3] = look[Role.CLOTH]
        out[4] = look[Role.HAT]; out[5] = look[Role.WHITE]; out[6] = look[Role.CLOTH_DARK]
        out[7] = look[Role.SLIME]; out[8] = look[Role.SLIME_DARK]
        out[9] = look[Role.COIN]; out[10] = look[Role.COIN_DARK]
        out[11] = look[Role.CLOUD]; out[12] = look[Role.CLOUD_SHADE]
        return out
    }

    private val pal = IntArray(16)

    /**
     * The shared side-scrolling platform scene: banded sky, clouds, rolling hills, a stone ground, a floating
     * ledge with spinning coins, a slime and the little hero who walks and hops. [cam] is the scroll in pixels.
     */
    fun platformer(
        f: PixelFrame, t: Float, look: IntArray,
        cam: Float = t * 22f, heroX: Int = f.w / 4, slimes: Boolean = true, banded: Boolean = true,
        heroT: Float = t
    ) {
        val w = f.w
        val h = f.h
        val ground = h - 18
        // Sky: banded gradient (flat when both ends match).
        val top = look[Role.SKY_TOP]
        val low = look[Role.SKY_LOW]
        for (y in 0 until ground) {
            val k = if (banded) floor(y / 4f) * 4f / ground else y.toFloat() / ground
            f.rect(0, y, w, 1, if (top == low) top else mix(top, low, k))
        }
        heroPal(look, pal)
        // Sun on tall frames.
        if (h >= 80) {
            val sx = w - 24
            val sy = 14
            for (dy in -6..6) for (dx in -6..6) if (dx * dx + dy * dy <= 34) f.set(sx + dx, sy + dy, look[Role.SUN])
        }
        // Clouds drift slower than the ground.
        for (k in 0 until 4) {
            val span = w + 40
            val x = ((k * 57 + 10 - cam * 0.3f) % span + span) % span - 20
            f.sprite(Sprites.CLOUD, x.toInt(), 6 + (k % 2) * 11, pal)
        }
        // Hills.
        val hill = look[Role.HILL]
        val hillLight = look[Role.HILL_LIGHT]
        for (x in 0 until w) {
            val wx = x + cam * 0.5f
            val hh = (h * 0.16f + 6f * sin(wx * 0.045f) + 4f * sin(wx * 0.11f + 1f)).toInt()
            val y0 = ground - hh
            f.rect(x, y0, 1, hh, hill)
            f.set(x, y0, hillLight)
            if ((x + y0) % 3 == 0) f.set(x, y0 + 1, hillLight)
        }
        // Ground: grass on top of stone blocks.
        val grass = look[Role.GRASS]
        val grassDark = look[Role.GRASS_DARK]
        val dirt = look[Role.DIRT]
        val dirtDark = look[Role.DIRT_DARK]
        val camI = floor(cam).toInt()
        for (y in ground until h) {
            val gy = y - ground
            for (x in 0 until w) {
                val wx = x + camI
                val color = when {
                    gy == 0 -> if (hash2(wx, 1) < 0.18f) grassDark else grass
                    gy == 1 -> if (hash2(wx, 2) < 0.45f) grassDark else grass
                    gy == 2 -> if (hash2(wx, 3) < 0.3f) grassDark else dirtDark
                    // Earth with scattered pebbles and a darker layer lower down.
                    else -> {
                        val pebble = hash2(wx shr 1, (gy - 3) shr 1)
                        when {
                            pebble < 0.025f -> look[Role.BRICK_LIGHT]
                            pebble < 0.09f -> dirtDark
                            gy == 10 || (gy == 11 && hash2(wx, 11) < 0.5f) -> dirtDark
                            else -> dirt
                        }
                    }
                }
                f.px[y * w + x] = color
            }
        }
        // Floating ledges with coins, one per 120 world pixels.
        val ledgeY = ground - 26
        val period = 120
        val first = floor((cam - 60f) / period).toInt()
        for (p in first..first + (w / period) + 2) {
            val lx = p * period + 70 - camI
            for (b in 0 until 4) ledgeBlock(f, lx + b * 8, ledgeY, look)
            for (i in 0 until 3) {
                val sprite = Sprites.GEM[if (frac(t * 1.5f + i * 0.33f) < 0.2f) 1 else 0]
                val bob = if (frac(t * 0.9f + i * 0.2f) < 0.5f) 0 else 1
                f.sprite(sprite, lx + 4 + i * 9, ledgeY - 12 + bob, pal)
            }
        }
        // A slime crawling left.
        if (slimes) {
            val span = w + 40
            val sx = ((w + 10 - t * 12f - cam).mod(span.toFloat())) - 20
            val sprite = if (frac(t * 2.5f) < 0.5f) Sprites.SLIME_A else Sprites.SLIME_B
            f.sprite(sprite, sx.toInt(), ground - 8, pal)
        }
        // The hero walks and hops now and then.
        val p = frac(heroT / 2.6f)
        val jump = if (p < 0.34f) (sin(p / 0.34f * PI.toFloat()) * 20f).toInt() else 0
        val walk = if (jump == 0 && frac(heroT * 4f) < 0.5f) Sprites.HERO_B else Sprites.HERO_A
        f.sprite(walk, heroX, ground - 14 - jump, pal)
    }

    /** One 8x8 block of a floating stone ledge, its top grown over with moss that drips down the edge. */
    fun ledgeBlock(f: PixelFrame, x: Int, y: Int, look: IntArray) {
        f.rect(x, y, 8, 8, look[Role.BRICK])
        f.rect(x, y + 7, 8, 1, look[Role.BRICK_DARK])
        f.rect(x + 7, y + 2, 1, 6, look[Role.BRICK_DARK])
        f.set(x + 1, y + 3, look[Role.BRICK_LIGHT])
        f.set(x + 2, y + 3, look[Role.BRICK_LIGHT])
        f.set(x + 4, y + 5, look[Role.BRICK_DARK])
        f.rect(x, y, 8, 2, look[Role.GRASS])
        f.set(x + (x * 3 and 7), y + 2, look[Role.GRASS])
        f.set(x + ((x * 5 + 3) and 7), y + 2, look[Role.GRASS_DARK])
        f.set(x + ((x * 5 + 3) and 7), y + 3, look[Role.GRASS_DARK])
    }

    /** A dark handheld bezel around a screen rectangle, with the power light. */
    fun bezel(c: Canvas, screen: RectF, u: Float, body: Int = 0xFF3A3F4A.toInt(), led: Int = 0xFFE0503A.toInt()) {
        val f = EmuKit.fill
        f.style = Paint.Style.FILL
        val pad = u * 5f
        rect.set(screen.left - pad, screen.top - pad, screen.right + pad, screen.bottom + pad)
        f.color = body
        c.drawRoundRect(rect, u * 3f, u * 3f, f)
        f.color = 0xFF1C2028.toInt()
        rect.set(screen.left - u * 1.2f, screen.top - u * 1.2f, screen.right + u * 1.2f, screen.bottom + u * 1.2f)
        c.drawRoundRect(rect, u, u, f)
        f.color = led
        c.drawCircle(screen.left - pad * 0.5f, screen.top + (screen.bottom - screen.top) * 0.3f, u * 1.1f, f)
    }

    /** A load dial and its percentage, centred on (cx, cy): green when [light], amber when heavy. */
    fun load(c: Canvas, cx: Float, cy: Float, u: Float, load: Float, light: Boolean) {
        val color = if (light) EmuKit.GREEN else EmuKit.AMBER
        EmuKit.gauge(c, cx - u * 7f, cy + u * 2f, u * 9.5f, load, color, u)
        EmuKit.label(c, EmuKit.num((load * 100f).roundToInt()) + "%", cx + u * 3.5f, cy - u * 2f, u * 8f, color, Paint.Align.LEFT)
    }

    /** The largest rectangle of [aspect] centred in the panel, at [fill] of its height. */
    fun fit(out: RectF, w: Float, h: Float, aspect: Float, fill: Float, cy: Float = h / 2f) {
        val sh = min(h * fill, w * fill / aspect)
        val sw = sh * aspect
        out.set((w - sw) / 2f, cy - sh / 2f, (w + sw) / 2f, cy + sh / 2f)
    }

    // ---- Colour helpers -------------------------------------------------------------------------------

    private val gbcLut = IntArray(256) { (255f * (it / 255f).pow(1.18f) * 0.93f + 10f).roundToInt().coerceIn(0, 255) }

    /** The Game Boy Color screen's response: channels bleed into each other and the curve flattens. */
    fun gbcCorrect(p: Int): Int {
        val r = (p shr 16) and 0xFF
        val g = (p shr 8) and 0xFF
        val b = p and 0xFF
        val r2 = (r * 26 + g * 4 + b * 2) shr 5
        val g2 = (g * 24 + b * 8) shr 5
        val b2 = (r * 6 + g * 4 + b * 22) shr 5
        return (0xFF shl 24) or (gbcLut[min(255, r2)] shl 16) or (gbcLut[min(255, g2)] shl 8) or gbcLut[min(255, b2)]
    }

    fun luma(p: Int): Float = (((p shr 16) and 0xFF) * 0.3f + ((p shr 8) and 0xFF) * 0.59f + (p and 0xFF) * 0.11f) / 255f

    /** Darkens or brightens a colour by [k] (1 = unchanged). */
    fun scale(p: Int, k: Float): Int {
        fun ch(s: Int) = (((p shr s) and 0xFF) * k).toInt().coerceIn(0, 255)
        return (0xFF shl 24) or (ch(16) shl 16) or (ch(8) shl 8) or ch(0)
    }

    // ---- A 3x5 pixel font for numbers in HUDs ---------------------------------------------------------

    private val DIGITS = arrayOf(
        "111101101101111", "010110010010111", "111001111100111", "111001111001111", "101101111001001",
        "111100111001111", "111100111101111", "111001001010010", "111101111101111", "111101111001111"
    )

    /** Draws digit [n] (0-9) with its top-left at (x, y), with a one-pixel [shadow] below and right. */
    fun digit(f: PixelFrame, n: Int, x: Int, y: Int, color: Int, shadow: Int) {
        val g = DIGITS[n.coerceIn(0, 9)]
        for (i in 0 until 15) if (g[i] == '1') f.set(x + i % 3 + 1, y + i / 3 + 1, shadow)
        for (i in 0 until 15) if (g[i] == '1') f.set(x + i % 3, y + i / 3, color)
    }
}
