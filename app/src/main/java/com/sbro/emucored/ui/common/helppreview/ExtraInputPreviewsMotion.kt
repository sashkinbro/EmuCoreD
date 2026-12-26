// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview


/* The game-menu handle's side, size and opacity. */

/** Handle side: the tab sits on the right or the left edge; pulling it brings the quick actions in from there. */
internal val handleSideDrawer = PreviewDrawer { c, w, h, t, second, scene, density ->
    Ck.begin(c, w, h, density, panel = false)
    scene.draw(c, w, h, t, Xi.opts)
    val left = second
    val cycle = 5f
    val p = Ck.frac(t / cycle) * cycle
    val pull = Ck.ease((p - 1.0f) / 0.6f) * (1f - Ck.ease((p - 1.6f) / 0.3f))
    val open = Ck.window(p, 1.45f, 4.2f, 0.35f)
    Xi.quickPanel(c, w, h, open, left)
    val edge = if (left) 0f else w
    val dir = if (left) 1f else -1f
    val hx = edge + dir * pull * w * 0.08f
    Xi.handle(c, hx, h * 0.5f, h, 0.7f * (1f - open * 0.6f), left)
    val fingerOn = Ck.window(p, 0.7f, 1.9f, 0.15f)
    if (fingerOn > 0f) Ck.finger(c, hx + dir * h * 0.03f, h * 0.5f, h * 0.06f, if (p in 0.95f..1.65f) 1f else 0f)
}

/** Handle size: a small or a big tab on the right edge; a tap shows how easy it is to hit. */
internal val handleSizeDrawer = PreviewDrawer { c, w, h, t, second, scene, density ->
    Ck.begin(c, w, h, density, panel = false)
    scene.draw(c, w, h, t, Xi.opts)
    val k = if (second) 1.6f else 0.6f
    Xi.handle(c, w, h * 0.5f, h, 0.75f, left = false, k = k)
    val p = Ck.frac(t / 2.6f) * 2.6f
    val tap = Ck.window(p, 0.9f, 1.2f, 0.06f)
    val near = Ck.window(p, 0.5f, 1.9f, 0.2f)
    if (near > 0f) {
        Ck.finger(c, w - h * 0.035f * k, h * 0.5f, h * 0.06f, tap, if (p in 0.95f..1.7f) (p - 0.95f) / 0.75f else -1f)
    }
    Ck.tag(c, if (second) "160%" else "60%", w / 2f, h * 0.1f, h * 0.055f, Ck.AMBER)
}

/** Handle opacity: the tab barely shows over the game, or stands out clearly. */
internal val handleOpacityDrawer = PreviewDrawer { c, w, h, t, second, scene, density ->
    Ck.begin(c, w, h, density, panel = false)
    scene.draw(c, w, h, t, Xi.opts)
    Xi.handle(c, w, h * 0.5f, h, if (second) 1f else 0.15f, left = false, k = 1.15f)
    Ck.tag(c, if (second) "100%" else "15%", w / 2f, h * 0.1f, h * 0.055f, Ck.AMBER)
}
