// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Canvas
import android.graphics.RectF
import kotlin.math.abs
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sign
import kotlin.math.sin

/*
 * 3DS input previews: the motion and touch sources (the phone itself or a DSU UDP server), the UDP
 * pad slot, the camera image and its flip, and gyro inversion.
 */

/** The game on a phone in the Single Screen layout, tilted by [gameDeg] inside the screen (the game's reaction). */
private fun phoneGame(c: Canvas, cx: Float, cy: Float, pw: Float, rotDeg: Float, gameDeg: Float, t: Float) {
    val save = Ck.phoneBegin(c, cx, cy, pw, pw / 2.05f, rotDeg)
    val s = RectF(Ck.screen)
    Ck.fill.color = Ck.BLACK
    c.drawRect(s, Ck.fill)
    Hh.layout(s, Hh.L_SINGLE, false)
    val top = RectF(Hh.top)
    c.save()
    c.clipRect(top)
    c.rotate(gameDeg, top.centerX(), top.centerY())
    Hh.r.set(top.left - top.width() * 0.2f, top.top - top.height() * 0.3f, top.right + top.width() * 0.2f, top.bottom + top.height() * 0.3f)
    Hh.world(c, RectF(Hh.r), t, speed = 0.6f)
    c.restore()
    c.restoreToCount(save)
}

/** A small gamepad that tilts, for the remote motion source. */
private fun tiltingPad(c: Canvas, cx: Float, cy: Float, s: Float, deg: Float) {
    c.save()
    c.rotate(deg, cx, cy)
    Ck.gamepad(c, cx, cy, s)
    c.restore()
}

/**
 * Motion source: Emulated uses the phone's own motion, so tilting the phone tilts the game. DSU UDP takes
 * motion from a server on the network: the phone lies still while a controller at the server tilts, and its
 * motion arrives as packets.
 */
internal val n3dsMotionSourceDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val a = sin(t * 1.3f) * 16f
    if (!after) {
        val pw = min(w * 0.64f, h * 0.56f * 2.05f)
        phoneGame(c, w / 2f, h * 0.5f, pw, a, -a * 0.8f, t)
        // Curved arrow over the phone showing the tilt.
        val strength = abs(sin(t * 1.3f))
        if (strength > 0.2f) {
            Ck.stroke.color = Ck.alpha(Ck.TEAL, strength * 0.85f)
            Ck.stroke.strokeWidth = 2.6f * Ck.d
            val rr = pw / 2.05f * 0.5f + 16f * Ck.d
            Hh.r.set(w / 2f - rr, h * 0.5f - rr, w / 2f + rr, h * 0.5f + rr)
            c.drawArc(Hh.r, -90f - 24f, 48f, false, Ck.stroke)
            val sv = sign(sin(t * 1.3f))
            val rad = Math.toRadians((-90f + 24f * sv).toDouble())
            Ck.arrowHead(
                c, w / 2f + (kotlin.math.cos(rad) * rr).toFloat(), h * 0.5f + (sin(rad) * rr).toFloat(),
                h * 0.03f, if (sv > 0f) 20f else 160f, Ck.alpha(Ck.TEAL, strength * 0.85f)
            )
        }
    } else {
        val sx = w * 0.16f
        val sy = h * 0.36f
        Hh.server(c, sx, sy, h * 0.3f, t)
        tiltingPad(c, sx, h * 0.8f, h * 0.13f, a * 1.4f)
        Hh.link(c, sx, sy + h * 0.17f, sx, h * 0.7f, 0x55FFFFFF)
        val pw = min(w * 0.56f, h * 0.58f * 2.05f)
        val px = w * 0.66f
        phoneGame(c, px, h * 0.55f, pw, 0f, -a, t)
        Hh.waves(c, sx + h * 0.2f, sy - h * 0.08f, h * 0.1f, t, Ck.TEAL)
        for (j in 0 until 3) {
            Hh.packet(c, sx + h * 0.2f, sy - h * 0.1f, px - pw * 0.48f, h * 0.45f, Ck.frac(t * 0.8f + j / 3f), 2.8f * Ck.d, Ck.TEAL)
        }
    }
}

/**
 * Touch source: Emulation Window takes touches from your finger on the phone's touch screen. DSU UDP takes
 * them from a server: a remote pointer moves over the touch screen while the finger has no effect.
 */
internal val n3dsTouchSourceDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val pw = if (after) min(w * 0.6f, h * 0.62f * 2.05f) else Hh.phoneWidth(w, h)
    val px = if (after) w * 0.64f else w / 2f
    val save = Hh.phone(c, px, h / 2f, pw)
    val s = RectF(Hh.phoneScreen)
    Hh.layout(s, Hh.L_SIDE, false)
    val bottom = RectF(Hh.bottom)
    Hh.world(c, Hh.top, t)
    if (!after) {
        Hh.touch(c, bottom, t)
        Hh.touchTap(c, bottom, t)
    } else {
        // The remote pointer walks over the slots; the selection follows it.
        val slot = floor(t / 1.2f).toInt() % 4
        Hh.touch(c, bottom, t, selected = slot)
        val m = bottom.height() * 0.06f
        val gap = bottom.width() * 0.035f
        val sw = (bottom.width() - 2f * m - 3f * gap) / 4f
        val q = Ck.ease(Ck.frac(t / 1.2f) / 0.4f)
        val prev = (slot + 3) % 4
        val x0 = bottom.left + m + prev * (sw + gap) + sw / 2f
        val x1 = bottom.left + m + slot * (sw + gap) + sw / 2f
        val x = if (slot == 0) x1 else x0 + (x1 - x0) * q
        val y = bottom.bottom - m - min(sw, bottom.height() * 0.28f) / 2f
        Ck.reticle(c, x, y, bottom.height() * 0.12f, Ck.AMBER)
    }
    c.restoreToCount(save)
    if (after) {
        val sx = w * 0.14f
        val sy = h * 0.5f
        Hh.server(c, sx, sy, h * 0.3f, t, Ck.AMBER)
        Hh.waves(c, sx + h * 0.2f, sy - h * 0.14f, h * 0.1f, t, Ck.AMBER)
        for (j in 0 until 3) {
            Hh.packet(c, sx + h * 0.2f, sy - h * 0.16f, px + pw * 0.2f, h * 0.5f, Ck.frac(t * 0.8f + j / 3f), 2.8f * Ck.d, Ck.AMBER)
        }
    }
}

/**
 * DSU pad: the server has four controller slots and the controller is plugged into slot 2. Pad 1 listens
 * to an empty slot, so nothing arrives and the hero stands still; Pad 2 matches and its input comes through.
 */
internal val n3dsUdpPadDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val sx = w * 0.14f
    val sy = h * 0.42f
    Hh.server(c, sx, sy, h * 0.32f, t)
    // The four slots beside the server.
    val slotX = sx + h * 0.27f
    val cell = h * 0.11f
    val chosen = if (after) 1 else 0
    for (i in 0 until 4) {
        val y = sy - cell * 2.1f + i * cell * 1.4f + cell * 0.7f
        Hh.r.set(slotX - cell / 2f, y - cell / 2f, slotX + cell / 2f, y + cell / 2f)
        Ck.fill.color = if (i == 1) Ck.alpha(Ck.TEAL, 0.85f) else 0x22FFFFFF
        c.drawRoundRect(Hh.r, cell * 0.2f, cell * 0.2f, Ck.fill)
        Ck.label(c, (i + 1).toString(), slotX, y, cell * 0.62f, if (i == 1) 0xFF0B1118.toInt() else Ck.MUTED)
        if (i == chosen) {
            Ck.stroke.color = Ck.AMBER
            Ck.stroke.strokeWidth = 1.8f * Ck.d
            Hh.r.inset(-3f * Ck.d, -3f * Ck.d)
            c.drawRoundRect(Hh.r, cell * 0.3f, cell * 0.3f, Ck.stroke)
        }
    }
    // The controller in slot 2.
    val padY = h * 0.85f
    Ck.gamepad(c, sx, padY, h * 0.1f)
    Hh.link(c, sx + h * 0.1f, padY - h * 0.03f, slotX - cell * 0.6f, sy - cell * 2.1f + cell * 2.1f, Ck.alpha(Ck.TEAL, 0.5f))
    // The phone listening to the chosen slot.
    val pw = min(w * 0.5f, h * 0.55f * 2.05f)
    val px = w * 0.7f
    val save = Ck.phoneBegin(c, px, h * 0.5f, pw, pw / 2.05f, 0f)
    val s = RectF(Ck.screen)
    Ck.fill.color = Ck.BLACK
    c.drawRect(s, Ck.fill)
    Hh.layout(s, Hh.L_SINGLE, false)
    Hh.world(c, Hh.top, if (after) t else 0.5f, speed = if (after) 1f else 0f)
    c.restoreToCount(save)
    val chosenY = sy - cell * 2.1f + chosen * cell * 1.4f + cell * 0.7f
    Hh.link(c, slotX + cell * 0.7f, chosenY, px - pw * 0.5f, h * 0.5f, Ck.alpha(if (after) Ck.TEAL else Ck.MUTED, 0.6f))
    if (after) {
        for (j in 0 until 3) Hh.packet(c, slotX + cell * 0.7f, chosenY, px - pw * 0.5f, h * 0.5f, Ck.frac(t * 0.8f + j / 3f), 2.6f * Ck.d, Ck.TEAL)
    } else {
        Ck.ban(c, (slotX + px - pw * 0.5f) / 2f, (chosenY + h * 0.5f) / 2f, 9f * Ck.d, Ck.RED)
    }
}

/** A photo card (the chosen image file) at (cx, cy). */
private fun photoCard(c: Canvas, cx: Float, cy: Float, s: Float, a: Float = 1f) {
    Hh.r.set(cx - s * 0.6f, cy - s * 0.48f, cx + s * 0.6f, cy + s * 0.48f)
    Ck.fill.color = Ck.alpha(0xFFEAF0F7.toInt(), a)
    c.drawRoundRect(Hh.r, s * 0.06f, s * 0.06f, Ck.fill)
    val box = RectF(cx - s * 0.52f, cy - s * 0.4f, cx + s * 0.52f, cy + s * 0.3f)
    Hh.photo(c, box)
}

/**
 * Camera: a game opens a 3DS camera. Off, the viewfinder only shows dark static; with Still image the picked
 * picture is fed in and appears in the game's viewfinder, a scan line passing over it.
 */
internal val n3dsCameraDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val s = h * 0.86f
    val cx = w * 0.64f
    Hh.console(c, cx, h / 2f, s)
    val top = RectF(Hh.top)
    Hh.touch(c, Hh.bottom, t)
    if (after) {
        Hh.photo(c, top)
        val p = Ck.frac(t / 2.2f)
        Ck.stroke.color = Ck.alpha(Ck.TEAL, 0.8f)
        Ck.stroke.strokeWidth = 1.6f * Ck.d
        val y = top.top + top.height() * p
        c.drawLine(top.left, y, top.right, y, Ck.stroke)
        Hh.viewfinder(c, top, Ck.WHITE)
        val px = w * 0.15f
        val py = h * 0.4f
        photoCard(c, px, py, h * 0.3f)
        for (j in 0 until 2) Hh.packet(c, px + h * 0.2f, py, top.left - 3f * Ck.d, top.centerY(), Ck.frac(t * 0.7f + j / 2f), 2.8f * Ck.d, Ck.TEAL)
    } else {
        Ck.fill.color = 0xFF0B1017.toInt()
        c.drawRect(top, Ck.fill)
        GfxGlitch.static(c, top, t, Ck.d, 140)
        Hh.viewfinder(c, top, Ck.alpha(Ck.WHITE, 0.5f))
        // A camera with a slash: nothing to show.
        val ix = w * 0.15f
        val iy = h * 0.4f
        val sz = h * 0.2f
        Hh.r.set(ix - sz * 0.6f, iy - sz * 0.35f, ix + sz * 0.6f, iy + sz * 0.45f)
        Ck.stroke.color = Ck.MUTED
        Ck.stroke.strokeWidth = 2f * Ck.d
        c.drawRoundRect(Hh.r, sz * 0.12f, sz * 0.12f, Ck.stroke)
        c.drawCircle(ix, iy + sz * 0.05f, sz * 0.22f, Ck.stroke)
        Ck.stroke.color = Ck.RED
        c.drawLine(ix - sz * 0.7f, iy + sz * 0.5f, ix + sz * 0.7f, iy - sz * 0.45f, Ck.stroke)
    }
}

/**
 * Camera flip: the picture on the left reaches the game's viewfinder as it is (None), or mirrored left to
 * right (Horizontal), turning over like a card.
 */
internal val n3dsCameraFlipDrawer = PreviewDrawer { c, w, h, t, after, _, density ->
    Ck.begin(c, w, h, density, panel = true)
    val px = w * 0.17f
    val py = h * 0.45f
    photoCard(c, px, py, h * 0.3f)
    val s = h * 0.86f
    val cx = w * 0.64f
    Hh.console(c, cx, h / 2f, s)
    val top = RectF(Hh.top)
    Hh.touch(c, Hh.bottom, t)
    val p = Ck.frac(t / 4f)
    val flip = if (after) 1f - 2f * Ck.ease((p - 0.25f) / 0.25f) else 1f
    c.save()
    c.clipRect(top)
    Ck.fill.color = 0xFF0B1017.toInt()
    c.drawRect(top, Ck.fill)
    c.scale(if (abs(flip) < 0.02f) 0.02f * sign(flip + 0.0001f) else flip, 1f, top.centerX(), top.centerY())
    Hh.photo(c, top)
    c.restore()
    Hh.viewfinder(c, top, Ck.WHITE)
    Ck.arrow(c, px + h * 0.22f, py, top.left - 6f * Ck.d, top.centerY(), 0x66FFFFFF, 2f * Ck.d)
}

/**
 * Invert gyro: the phone turns (or tilts, for the vertical axis) and the aim on the 3DS screen moves the
 * same way, or the opposite way when inverted.
 */
internal class N3dsGyroInvertDrawer(private val vertical: Boolean) : PreviewDrawer {
    override fun draw(c: Canvas, w: Float, h: Float, t: Float, after: Boolean, scene: MiniScene, density: Float) {
        Ck.begin(c, w, h, density, panel = true)
        val v = sin(t * 1.4f)
        val strength = abs(v)
        val sv = sign(v)
        val px = w * 0.2f
        val py = h * 0.5f
        if (vertical) {
            Xi.phoneEdge(c, px, py, h * 0.5f, -v * 20f)
            if (strength > 0.15f) {
                val ex = px + h * 0.3f
                Ck.arrow(c, ex, py, ex, py - sv * h * 0.18f, Ck.alpha(Ck.TEAL, strength * 0.85f), 2.6f * Ck.d)
            }
        } else {
            val save = Ck.phoneBegin(c, px, py, h * 0.46f, h * 0.23f, v * 18f)
            Ck.fill.color = Ck.BLACK
            c.drawRect(Ck.screen, Ck.fill)
            Hh.layout(RectF(Ck.screen), Hh.L_SIDE, false)
            Hh.world(c, Hh.top, t)
            Hh.touch(c, Hh.bottom, t)
            c.restoreToCount(save)
            if (strength > 0.15f) {
                Ck.stroke.color = Ck.alpha(Ck.TEAL, strength * 0.85f)
                Ck.stroke.strokeWidth = 2.6f * Ck.d
                val rr = h * 0.3f
                Hh.r.set(px - rr, py - rr, px + rr, py + rr)
                c.drawArc(Hh.r, -90f - 22f, 44f, false, Ck.stroke)
                val endDeg = -90f + 22f * sv
                val rad = Math.toRadians(endDeg.toDouble())
                Ck.arrowHead(
                    c, px + (kotlin.math.cos(rad) * rr).toFloat(), py + (sin(rad) * rr).toFloat(),
                    h * 0.03f, if (sv > 0f) 0f else 180f, Ck.alpha(Ck.TEAL, strength * 0.85f)
                )
            }
        }
        // The 3DS upper screen with the aim.
        val sh = h * 0.6f
        val sw = sh * Hh.TOP_W / Hh.TOP_H
        val box = RectF(w * 0.96f - sw, h / 2f - sh / 2f, w * 0.96f, h / 2f + sh / 2f)
        Ck.arrow(c, px + h * 0.38f, py, box.left - 6f * Ck.d, py, 0x55FFFFFF, 2f * Ck.d)
        Hh.bezel(c, box)
        Hh.world(c, box, t, speed = 0.4f)
        val m = if (after) -1f else 1f
        val color = if (after) Ck.AMBER else Ck.TEAL
        val push = v * 0.85f * m
        val ox = if (vertical) 0f else push * box.width() * 0.36f
        val oy = if (vertical) -push * box.height() * 0.34f else 0f
        val ax = box.centerX() + ox
        val ay = box.centerY() + oy
        if (strength > 0.15f) {
            Ck.arrow(
                c, box.centerX(), box.centerY(),
                box.centerX() + (if (vertical) 0f else sign(ox) * box.width() * 0.4f),
                box.centerY() + (if (vertical) sign(oy) * box.height() * 0.38f else 0f),
                Ck.alpha(color, strength * 0.6f), 2.4f * Ck.d
            )
        }
        Ck.reticle(c, ax, ay, max(7f * Ck.d, box.height() * 0.1f), color)
    }
}
