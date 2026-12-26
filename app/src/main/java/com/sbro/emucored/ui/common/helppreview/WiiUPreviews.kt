// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import android.graphics.Canvas
import com.sbro.emucored.R

private val OFF_ON = R.string.help_preview_off to R.string.help_preview_on
private const val BODY = 0xFF23272E.toInt()
private const val EDGE = 0xFF454C58.toInt()
private const val KEY = 0xFFD8DEE6.toInt()

/** The game picture in a rectangle, as large as its frame. */
private fun picture(c: Canvas, scene: MiniScene, l: Float, t: Float, r: Float, b: Float, time: Float) {
    c.save()
    c.clipRect(l, t, r, b)
    c.translate(l, t)
    scene.draw(c, r - l, b - t, time, SceneOptions())
    c.restore()
}

private fun stick(c: Canvas, x: Float, y: Float, r: Float) {
    Dsk.dot(c, x, y, r, EDGE)
    Dsk.dot(c, x, y, r * 0.66f, KEY)
}

private fun faceButtons(c: Canvas, x: Float, y: Float, s: Float) {
    for ((dx, dy) in listOf(0f to -1f, 0f to 1f, -1f to 0f, 1f to 0f)) Dsk.dot(c, x + dx * s, y + dy * s, s * 0.45f, KEY)
}

private fun cross(c: Canvas, x: Float, y: Float, s: Float) {
    Dsk.rr(c, x - s * 1.3f, y - s * 0.42f, x + s * 1.3f, y + s * 0.42f, s * 0.2f, KEY)
    Dsk.rr(c, x - s * 0.42f, y - s * 1.3f, x + s * 0.42f, y + s * 1.3f, s * 0.2f, KEY)
}

/** The GamePad: a flat body with the screen in the middle, a stick above the cross and above the buttons. */
private fun gamePad(c: Canvas, scene: MiniScene, cx: Float, cy: Float, width: Float, time: Float) {
    val height = width * 0.52f
    val l = cx - width / 2f
    val t = cy - height / 2f
    Dsk.rr(c, l, t, l + width, t + height, height * 0.22f, BODY)
    Dsk.rrStroke(c, l, t, l + width, t + height, height * 0.22f, EDGE, width * 0.008f)
    picture(c, scene, l + width * 0.21f, t + height * 0.14f, l + width * 0.79f, t + height * 0.77f, time)
    val s = width * 0.028f
    for (side in listOf(0.105f, 0.895f)) stick(c, l + width * side, t + height * 0.27f, width * 0.05f)
    cross(c, l + width * 0.105f, t + height * 0.62f, s)
    faceButtons(c, l + width * 0.895f, t + height * 0.62f, s * 1.15f)
    Dsk.dot(c, cx, t + height * 0.885f, s * 0.7f, EmuKit.BLUE)
}

private fun tv(c: Canvas, scene: MiniScene, cx: Float, cy: Float, width: Float, time: Float) {
    val height = width * 9f / 16f
    val rim = width * 0.018f
    Dsk.rr(c, cx - width / 2f - rim, cy - height / 2f - rim, cx + width / 2f + rim, cy + height / 2f + rim, rim, BODY)
    picture(c, scene, cx - width / 2f, cy - height / 2f, cx + width / 2f, cy + height / 2f, time)
    Dsk.rr(c, cx - width * 0.16f, cy + height / 2f + rim * 2f, cx + width * 0.16f, cy + height / 2f + rim * 3.2f, rim * 0.5f, EDGE)
}

/** Which of the two pictures is the large one; the other goes to the second screen. */
private val wiiUMainScreen = PreviewDrawer { c, w, h, t, gamePadMain, scene, _ ->
    EmuKit.backdrop(c, w, h)
    val large = minOf(w * 0.6f, h * 1.15f)
    val small = minOf(w * 0.27f, h * 0.5f)
    if (gamePadMain) {
        gamePad(c, scene, w * 0.35f, h * 0.48f, large, t)
        tv(c, scene, w * 0.83f, h * 0.66f, small, t)
    } else {
        tv(c, scene, w * 0.35f, h * 0.45f, large, t)
        gamePad(c, scene, w * 0.83f, h * 0.68f, small, t)
    }
}

/** The GamePad with its own screen, and the Pro Controller, which has none. */
private val wiiUController = PreviewDrawer { c, w, h, t, pro, scene, _ ->
    EmuKit.backdrop(c, w, h)
    val cx = w / 2f
    val cy = h / 2f
    if (!pro) {
        gamePad(c, scene, cx, cy, minOf(w * 0.84f, h * 1.5f), t)
        return@PreviewDrawer
    }
    val width = minOf(w * 0.66f, h * 1.1f)
    for (side in listOf(-1f, 1f)) {
        c.save()
        c.rotate(-side * 16f, cx + side * width * 0.38f, cy + width * 0.12f)
        Dsk.rr(c, cx + side * width * 0.38f - width * 0.1f, cy - width * 0.12f, cx + side * width * 0.38f + width * 0.1f,
            cy + width * 0.34f, width * 0.1f, BODY)
        c.restore()
    }
    Dsk.rr(c, cx - width / 2f, cy - width * 0.24f, cx + width / 2f, cy + width * 0.17f, width * 0.17f, BODY)
    for (side in listOf(-1f, 1f)) stick(c, cx + side * width * 0.36f, cy - width * 0.11f, width * 0.07f)
    cross(c, cx - width * 0.2f, cy + width * 0.06f, width * 0.04f)
    faceButtons(c, cx + width * 0.2f, cy + width * 0.06f, width * 0.048f)
    Dsk.dot(c, cx, cy + width * 0.06f, width * 0.026f, EmuKit.BLUE)
}

/** A 16:9 picture on a wider phone: with bars at the sides, or stretched over all of it. */
private val wiiUAspect = PreviewDrawer { c, w, h, t, stretched, scene, _ ->
    val inset = if (stretched) 0f else w * 0.1f
    c.drawColor(0xFF000000.toInt())
    c.save()
    if (stretched) c.scale(1.25f, 1f)
    val width = w * 0.8f
    picture(c, scene, inset, 0f, inset + width, h, t)
    c.restore()
}

/** Without the exact order of the GPU's work an object may be drawn before what lies behind it: it flickers. */
private val wiiUBarriers = PreviewDrawer { c, w, h, t, exact, scene, _ ->
    picture(c, scene, 0f, 0f, w, h, t)
    val size = minOf(w, h) * 0.3f
    val x = w * 0.5f
    val y = h * 0.52f
    val step = (t * 9f).toInt()
    val lost = !exact && step % 5 in 1..2
    val shift = if (!exact && step % 7 == 3) size * 0.35f else 0f
    Dsk.fill.color = EmuKit.alpha(0xFF000000.toInt(), 0.45f)
    c.drawOval(x - size * 0.6f + shift, y + size * 0.42f, x + size * 0.6f + shift, y + size * 0.62f, Dsk.fill)
    if (!lost) {
        Dsk.rr(c, x - size / 2f, y - size / 2f, x + size / 2f, y + size / 2f, size * 0.14f, EmuKit.AMBER)
        Dsk.rr(c, x - size * 0.3f, y - size * 0.3f, x + size * 0.3f, y + size * 0.3f, size * 0.08f, EmuKit.GOLD)
    } else {
        Dsk.rrStroke(c, x - size / 2f, y - size / 2f, x + size / 2f, y + size / 2f, size * 0.14f, EmuKit.CORAL, size * 0.05f)
    }
}

/** The work of the processor and of the GPU on one time line; a waiting processor leaves gaps. */
private val wiiUGpuSync = PreviewDrawer { c, w, h, t, waits, _, _ ->
    EmuKit.backdrop(c, w, h)
    val bar = h * 0.2f
    val unit = minOf(w * 0.3f, h * 0.8f)
    val period = if (waits) unit * 1.35f else unit
    val offset = Dsk.frac(t * 0.35f) * period
    c.save()
    c.clipRect(w * 0.06f, 0f, w * 0.94f, h)
    var x = w * 0.06f - offset - period
    while (x < w) {
        val cpuEnd = x + unit * if (waits) 0.55f else 0.92f
        Dsk.rr(c, x, h * 0.22f, cpuEnd, h * 0.22f + bar, bar * 0.25f, Dsk.CPU_C)
        val gpuStart = x + unit * 0.55f
        val gpuEnd = gpuStart + unit * 0.72f
        Dsk.rr(c, gpuStart, h * 0.58f, gpuEnd, h * 0.58f + bar, bar * 0.25f, Dsk.GPU_C)
        if (waits) {
            Dsk.dashed(c, cpuEnd, h * 0.22f + bar / 2f, gpuEnd, h * 0.22f + bar / 2f, EmuKit.MUTED, h * 0.012f)
            Dsk.line(c, gpuEnd, h * 0.58f, gpuEnd, h * 0.22f + bar, EmuKit.MUTED, h * 0.012f)
        }
        x += period
    }
    c.restore()
}

/** The picture appears tile by tile, or all of it at once from top to bottom. */
private val wiiUTiles = PreviewDrawer { c, w, h, t, whole, scene, _ ->
    c.drawColor(0xFF0A0F16.toInt())
    val columns = 5
    val rows = 3
    val progress = (Dsk.frac(t * 0.28f) * 1.25f).coerceAtMost(1f)
    if (whole) {
        picture(c, scene, 0f, 0f, w, h * progress, t)
        if (progress < 1f) Dsk.line(c, 0f, h * progress, w, h * progress, EmuKit.TEAL, h * 0.014f)
        return@PreviewDrawer
    }
    val done = progress * columns * rows
    for (index in 0 until columns * rows) {
        val l = w * (index % columns) / columns
        val top = h * (index / columns) / rows
        val r = l + w / columns
        val b = top + h / rows
        if (index < done.toInt()) {
            c.save()
            c.clipRect(l, top, r, b)
            scene.draw(c, w, h, t, SceneOptions())
            c.restore()
        }
        val current = index == done.toInt()
        Dsk.rrStroke(c, l, top, r, b, 0f, if (current) EmuKit.TEAL else EmuKit.alpha(EmuKit.INK, 0.16f), h * if (current) 0.014f else 0.006f)
    }
}

/** Three threads of a game share one processor: short turns or long ones. */
private val wiiUThreadSlice = PreviewDrawer { c, w, h, t, long, _, _ ->
    EmuKit.backdrop(c, w, h)
    val colors = intArrayOf(EmuKit.TEAL, EmuKit.AMBER, EmuKit.BLUE)
    val slice = w * if (long) 0.24f else 0.07f
    val lane = h * 0.2f
    val offset = Dsk.frac(t * (if (long) 0.15f else 0.5f)) * slice * 3f
    for (row in 0..2) {
        val y = h * (0.14f + row * 0.26f)
        Dsk.rr(c, w * 0.06f, y, w * 0.94f, y + lane, lane * 0.2f, Dsk.PANEL)
    }
    c.save()
    c.clipRect(w * 0.06f, 0f, w * 0.94f, h)
    var x = w * 0.06f - offset
    var turn = 0
    while (x < w) {
        val row = turn % 3
        val y = h * (0.14f + row * 0.26f)
        Dsk.rr(c, x + slice * 0.04f, y, x + slice * 0.96f, y + lane, minOf(lane, slice) * 0.2f, colors[row])
        x += slice
        turn++
    }
    c.restore()
}

/** Load of the processor cores, the fastest one last, and the heat of the device. */
private val wiiUPowerSaving = PreviewDrawer { c, w, h, t, saving, _, _ ->
    EmuKit.backdrop(c, w, h)
    val load = if (saving) floatArrayOf(0.55f, 0.5f, 0.42f, 0f) else floatArrayOf(0.6f, 0.7f, 0.78f, 0.95f)
    val width = w * 0.13f
    val bottom = h * 0.84f
    val full = h * 0.66f
    for (core in load.indices) {
        val x = w * (0.09f + core * 0.165f)
        Dsk.rr(c, x, bottom - full, x + width, bottom, width * 0.16f, Dsk.PANEL)
        if (load[core] == 0f) {
            Dsk.rrStroke(c, x, bottom - full, x + width, bottom, width * 0.16f, Dsk.FAINT, h * 0.01f)
            continue
        }
        val level = (load[core] + 0.05f * kotlin.math.sin(t * 5f + core * 1.7f)).coerceIn(0.05f, 1f)
        Dsk.rr(c, x, bottom - full * level, x + width, bottom, width * 0.16f, EmuKit.mix(EmuKit.GREEN, EmuKit.CORAL, (level - 0.4f) * 1.8f))
    }
    val heat = if (saving) 0.35f else 0.82f + 0.03f * kotlin.math.sin(t * 2f)
    val x = w * 0.86f
    val radius = minOf(w, h) * 0.075f
    val color = EmuKit.mix(EmuKit.BLUE, EmuKit.CORAL, (heat - 0.3f) * 1.8f)
    Dsk.rr(c, x - radius * 0.55f, h * 0.16f, x + radius * 0.55f, bottom - radius, radius * 0.55f, Dsk.PANEL_HI)
    Dsk.rr(c, x - radius * 0.32f, bottom - radius - (h * 0.6f) * heat, x + radius * 0.32f, bottom - radius, radius * 0.3f, color)
    Dsk.dot(c, x, bottom - radius, radius, color)
}

/** A loading screen, silent or with its sound. */
private val wiiUBootSound = PreviewDrawer { c, w, h, t, sound, _, _ ->
    EmuKit.backdrop(c, w, h)
    val cx = w / 2f
    val cy = h * 0.4f
    val size = minOf(w, h) * 0.13f
    val color = if (sound) EmuKit.TEAL else EmuKit.MUTED
    Dsk.rr(c, cx - size * 1.3f, cy - size * 0.45f, cx - size * 0.5f, cy + size * 0.45f, size * 0.12f, color)
    Dsk.path.rewind()
    Dsk.path.moveTo(cx - size * 0.75f, cy - size * 0.4f)
    Dsk.path.lineTo(cx, cy - size)
    Dsk.path.lineTo(cx, cy + size)
    Dsk.path.lineTo(cx - size * 0.75f, cy + size * 0.4f)
    Dsk.path.close()
    Dsk.fill.color = color
    c.drawPath(Dsk.path, Dsk.fill)
    if (sound) {
        for (wave in 0..2) {
            val phase = Dsk.frac(t * 0.8f + wave / 3f)
            val radius = size * (0.5f + phase * 1.6f)
            Dsk.stroke.color = EmuKit.alpha(color, 1f - phase)
            Dsk.stroke.strokeWidth = size * 0.14f
            c.drawArc(cx + size * 0.1f - radius, cy - radius, cx + size * 0.1f + radius, cy + radius, -42f, 84f, false, Dsk.stroke)
        }
    } else {
        Dsk.line(c, cx + size * 0.35f, cy - size * 0.4f, cx + size * 1.15f, cy + size * 0.4f, color, size * 0.16f)
        Dsk.line(c, cx + size * 0.35f, cy + size * 0.4f, cx + size * 1.15f, cy - size * 0.4f, color, size * 0.16f)
    }
    val progress = Dsk.frac(t * 0.2f)
    Dsk.rr(c, w * 0.2f, h * 0.76f, w * 0.8f, h * 0.81f, h * 0.025f, Dsk.PANEL_HI)
    Dsk.rr(c, w * 0.2f, h * 0.76f, w * (0.2f + 0.6f * progress.coerceAtLeast(0.05f)), h * 0.81f, h * 0.025f, EmuKit.BLUE)
}

/** An encrypted game: locked without the console's key, and playing once the key has turned in the lock. */
private val consoleKeys = PreviewDrawer { c, w, h, t, added, scene, _ ->
    EmuKit.backdrop(c, w, h)
    val l = w * 0.24f
    val r = w * 0.76f
    val top = h * 0.14f
    val b = top + (r - l) * 9f / 16f
    val phase = Dsk.frac(t / 5f)
    // The key slides in, turns, and the lock goes away; at the end of the loop it is locked again.
    val near = if (added) Dsk.smooth(0.04f, 0.2f, phase) else 0f
    val turn = if (added) Dsk.smooth(0.2f, 0.3f, phase) else 0f
    val open = if (added) Dsk.window(phase, 0.3f, 0.4f, 0.94f, 1f) else 0f
    Dsk.rr(c, l - w * 0.012f, top - w * 0.012f, r + w * 0.012f, b + w * 0.012f, w * 0.02f, BODY)
    if (open > 0f) picture(c, scene, l, top, r, b, t)
    Dsk.fill.color = EmuKit.alpha(Dsk.PANEL, 1f - open)
    c.drawRect(l, top, r, b, Dsk.fill)
    if (open < 1f) {
        val shown = 1f - open
        val cx = w / 2f
        val cy = (top + b) / 2f + h * 0.04f
        val size = h * 0.13f
        val metal = EmuKit.alpha(EmuKit.MUTED, shown)
        Dsk.stroke.color = metal
        Dsk.stroke.strokeWidth = size * 0.26f
        val lift = turn * size * 0.45f
        c.drawArc(cx - size * 0.55f, cy - size * 1.55f - lift, cx + size * 0.55f, cy - size * 0.45f - lift, 180f, 180f, false, Dsk.stroke)
        Dsk.line(c, cx - size * 0.55f, cy - size - lift, cx - size * 0.55f, cy - size * 0.4f, metal, size * 0.26f)
        if (turn == 0f) Dsk.line(c, cx + size * 0.55f, cy - size, cx + size * 0.55f, cy - size * 0.4f, metal, size * 0.26f)
        Dsk.rr(c, cx - size, cy - size * 0.55f, cx + size, cy + size * 0.95f, size * 0.24f, EmuKit.alpha(if (added) EmuKit.TEAL else EmuKit.CORAL, shown))
        Dsk.dot(c, cx, cy + size * 0.2f, size * 0.24f, EmuKit.alpha(BODY, shown))
        if (added) {
            c.save()
            c.translate(cx + (1f - near) * w * 0.4f, cy + size * 0.2f)
            c.rotate(90f * turn)
            val gold = EmuKit.alpha(EmuKit.AMBER, shown)
            Dsk.line(c, 0f, 0f, size * 1.5f, 0f, gold, size * 0.2f)
            Dsk.line(c, size * 0.15f, 0f, size * 0.15f, size * 0.35f, gold, size * 0.18f)
            Dsk.line(c, size * 0.5f, 0f, size * 0.5f, size * 0.28f, gold, size * 0.18f)
            Dsk.stroke.color = gold
            Dsk.stroke.strokeWidth = size * 0.22f
            c.drawCircle(size * 1.95f, 0f, size * 0.42f, Dsk.stroke)
            c.restore()
        }
    }
    Dsk.rr(c, l, h * 0.83f, r, h * 0.87f, h * 0.02f, Dsk.PANEL_HI)
    if (open > 0f) Dsk.rr(c, l, h * 0.83f, l + (r - l) * open, h * 0.87f, h * 0.02f, EmuKit.TEAL)
}

private val keysPreview = CustomPreview(consoleKeys, usesScene = true, layout = PreviewLayout.SideBySide,
    labels = R.string.wiiu_keys_none to R.string.wiiu_otp_added)

/** Help previews for the Wii U options. What works as on another console shows the same picture as there. */
internal val wiiUPreviews: List<Pair<Int, CustomPreview>> by lazy {
    val same = (gcWiiPreviews + gcWiiSysPreviews + handheldPreviews + controlsPreviews + retroPreviews).toMap()
    fun like(help: Int) = same.getValue(help)
    val auto = R.string.settings_aspect_ratio_auto
    listOf(
        R.string.n3ds_keys_desc to keysPreview,
        R.string.wii_keys_desc to keysPreview,
        R.string.wiiu_keys_desc to keysPreview,
        R.string.wiiu_otp_desc to keysPreview,
        R.string.core_option_help_wiiu_resolution to like(R.string.core_option_help_resolution).labeled(labelText = previewTexts("1x", "3x")),
        R.string.core_option_help_wiiu_aspect_ratio to CustomPreview(wiiUAspect, usesScene = true,
            layout = PreviewLayout.SideBySide, labels = auto to R.string.settings_core_choice_stretch),
        R.string.core_option_help_wiiu_main_screen to CustomPreview(wiiUMainScreen, usesScene = true,
            layout = PreviewLayout.SideBySide, labelText = previewTexts("TV", "GamePad")),
        R.string.core_option_help_wiiu_upscale_filter to like(R.string.core_option_help_texture_filtering),
        R.string.core_option_help_wiiu_downscale_filter to like(R.string.core_option_help_texture_filtering),
        R.string.core_option_help_wiiu_accurate_barriers to CustomPreview(wiiUBarriers, usesScene = true, labels = OFF_ON),
        R.string.core_option_help_wiiu_gpu_sync to CustomPreview(wiiUGpuSync, layout = PreviewLayout.SideBySide,
            labels = R.string.gcwii_choice_fast to R.string.core_option_wiiu_full),
        R.string.core_option_help_wiiu_turnip_sysmem to CustomPreview(wiiUTiles, usesScene = true,
            layout = PreviewLayout.SideBySide, labels = OFF_ON),
        R.string.core_option_help_wiiu_thread_quantum to CustomPreview(wiiUThreadSlice, layout = PreviewLayout.SideBySide,
            labelText = previewTexts("20000", "100000")),
        R.string.core_option_help_wiiu_power_saving to CustomPreview(wiiUPowerSaving, layout = PreviewLayout.SideBySide,
            labels = OFF_ON),
        R.string.core_option_help_wiiu_boot_sound to CustomPreview(wiiUBootSound, layout = PreviewLayout.SideBySide,
            labels = OFF_ON),
        R.string.core_option_help_wiiu_upscale_sharpness to like(R.string.core_option_help_disable_copy_filter)
            .labeled(labels = R.string.help_preview_less to R.string.help_preview_more),
        R.string.core_option_help_wiiu_vsync to like(R.string.core_option_help_vsync),
        R.string.core_option_help_wiiu_async_shaders to like(R.string.core_option_help_backend_multithreading),
        R.string.core_option_help_wiiu_accurate_shader_math to like(R.string.legacy_help_3ds_shaders_accurate_mul),
        R.string.core_option_help_wiiu_cpu_backend to like(R.string.core_option_help_cpu_backend),
        R.string.core_option_help_wiiu_language to like(R.string.legacy_help_3ds_language),
        R.string.core_option_help_wiiu_volume to like(R.string.core_option_help_volume),
        R.string.core_option_help_wiiu_gamepad_volume to like(R.string.core_option_help_volume),
        R.string.core_option_help_wiiu_audio_latency to like(R.string.core_option_help_audio_buffer_size),
        R.string.core_option_help_wiiu_controller to CustomPreview(wiiUController, usesScene = true,
            layout = PreviewLayout.SideBySide, labelText = previewTexts("GamePad", "Pro Controller")),
        R.string.core_option_help_wiiu_other_controllers to like(R.string.core_option_help_wii_profile),
        R.string.core_option_help_wiiu_motion to like(R.string.settings_help_gyro_mode).labeled(labels = OFF_ON),
        R.string.core_option_help_wiiu_motion_stick to like(R.string.settings_help_gyro_mode).labeled(labels = OFF_ON),
        R.string.core_option_help_wiiu_rumble to like(R.string.settings_help_pad_vibration)
    )
}
