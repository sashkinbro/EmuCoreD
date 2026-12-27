// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.RectF
import com.sbro.emucored.R

private val OFF_ON = R.string.help_preview_off to R.string.help_preview_on

/** The four shades of the console for every role of the scene, 0 for the dark background. */
private val SHADE_OF_ROLE = intArrayOf(
    0, 0, 1, 1, 1, 2,
    3, 2, 1, 0, 2, 1, 3,
    0, 3, 2, 1, 3, 3,
    2, 1, 3, 2, 2
)

/** Colours for the four shades, the background first. */
private fun shades(vararg colors: Long) = IntArray(Role.COUNT) { colors[SHADE_OF_ROLE[it]].toInt() }

private val RED = shades(0xFF000000, 0xFF550000, 0xFFAA0000, 0xFFFF0000)
private val GREEN = shades(0xFF000000, 0xFF005526, 0xFF00AA4C, 0xFF00FF73)
private val ARCADE = shades(0xFF050A24, 0xFFE0301E, 0xFF2E7DF0, 0xFFFFE14D)
private val NEON = shades(0xFF0B0614, 0xFF7A1FA2, 0xFF00B8D4, 0xFFF4FF81)
private val JADE = shades(0xFF050805, 0xFF1A7366, 0xFF8CBF59, 0xFFF7F5D9)
private val OCEAN = shades(0xFF03050A, 0xFF1A59A6, 0xFF8CCCE6, 0xFFF2FAFF)

/** What a colour pack does: every object has colours of its own, and the background stays dark. */
private val PACK = RetroLooks.SNES.copyOf().also {
    it[Role.SKY_TOP] = 0xFF05071A.toInt()
    it[Role.SKY_LOW] = 0xFF141B3C.toInt()
}

/** The scene as one eye sees it; what is near stands further aside for the [rightEye] than what is far. */
private fun eye(key: String, t: Float, look: IntArray, w: Int = 128, rightEye: Boolean = false): PixelFrame {
    val f = RetroKit.frame(key, w, 72)
    RetroKit.platformer(f, t, look, cam = t * 14f + if (rightEye) 3f else 0f, heroX = w / 4 - if (rightEye) 5 else 0, heroT = t)
    return f
}

private fun colours(before: IntArray, after: IntArray) = PreviewDrawer { c, w, h, t, second, _, _ ->
    RetroKit.fill(c, eye(if (second) "vbB" else "vbA", t, if (second) after else before), w, h)
}

/** One picture for both eyes, or a picture for each with the depth between them. */
private val vbView = PreviewDrawer { c, w, h, t, both, _, _ ->
    EmuKit.backdrop(c, w, h)
    val screen = RectF()
    if (!both) {
        RetroKit.fit(screen, w, h, 12f / 7f, 0.86f)
        eye("vbL", t, RED).drawTo(c, screen)
        return@PreviewDrawer
    }
    val width = w * 0.46f
    val top = (h - width * 7f / 12f) / 2f
    for (right in listOf(false, true)) {
        val left = w * if (right) 0.51f else 0.03f
        screen.set(left, top, left + width, top + width * 7f / 12f)
        eye(if (right) "vbR" else "vbL", t, RED, rightEye = right).drawTo(c, screen)
    }
}

/** The batteries of the console: full, or almost empty with the warning a game shows then. */
private val vbLowBattery = PreviewDrawer { c, w, h, t, low, _, _ ->
    EmuKit.backdrop(c, w, h)
    val unit = minOf(w, h) * 0.1f
    val cx = w / 2f
    val cy = h * if (low) 0.62f else 0.5f
    val color = if (low) EmuKit.CORAL else EmuKit.GREEN
    Dsk.rrStroke(c, cx - unit * 2.6f, cy - unit * 1.3f, cx + unit * 2.6f, cy + unit * 1.3f, unit * 0.4f, EmuKit.MUTED, unit * 0.2f)
    Dsk.rr(c, cx + unit * 2.75f, cy - unit * 0.55f, cx + unit * 3.15f, cy + unit * 0.55f, unit * 0.15f, EmuKit.MUTED)
    for (cell in 0 until if (low) 1 else 4) {
        val left = cx - unit * (2.25f - cell * 1.15f)
        Dsk.rr(c, left, cy - unit * 0.95f, left + unit * 0.95f, cy + unit * 0.95f, unit * 0.18f, color)
    }
    if (low && Dsk.frac(t * 0.9f) < 0.65f) {
        val top = h * 0.14f
        Dsk.path.rewind()
        Dsk.path.moveTo(cx, top)
        Dsk.path.lineTo(cx + unit * 1.35f, top + unit * 2.3f)
        Dsk.path.lineTo(cx - unit * 1.35f, top + unit * 2.3f)
        Dsk.path.close()
        Dsk.fill.color = EmuKit.AMBER
        c.drawPath(Dsk.path, Dsk.fill)
        Dsk.line(c, cx, top + unit * 0.85f, cx, top + unit * 1.45f, Dsk.PANEL, unit * 0.26f)
        Dsk.dot(c, cx, top + unit * 1.95f, unit * 0.16f, Dsk.PANEL)
    }
}

/** Help previews for the Virtual Boy options that no other console has. */
internal val vbPreviews: List<Pair<Int, CustomPreview>> = listOf(
    R.string.core_option_help_vb_colour_mode to CustomPreview(colours(RED, PACK),
        labels = R.string.core_option_vb_tint to R.string.core_option_vb_colours_game),
    R.string.core_option_help_vb_colour_packs to CustomPreview(colours(RED, PACK), labels = OFF_ON),
    R.string.core_option_help_vb_colour_palette to CustomPreview(colours(ARCADE, NEON),
        labels = R.string.core_option_vb_arcade to R.string.core_option_vb_neon),
    R.string.core_option_help_vb_colour_gradient to CustomPreview(colours(JADE, OCEAN),
        labels = R.string.core_option_vb_jade to R.string.core_option_vb_ocean),
    R.string.core_option_help_vb_colour_tint to CustomPreview(colours(RED, GREEN),
        labels = R.string.core_option_vb_red to R.string.core_option_vb_green),
    R.string.core_option_help_vb_view_mode to CustomPreview(vbView, layout = PreviewLayout.SideBySide,
        labels = R.string.core_option_vb_left_eye to R.string.settings_core_choice_layout_side_by_side),
    R.string.core_option_help_vb_low_battery to CustomPreview(vbLowBattery, layout = PreviewLayout.SideBySide, labels = OFF_ON)
)
