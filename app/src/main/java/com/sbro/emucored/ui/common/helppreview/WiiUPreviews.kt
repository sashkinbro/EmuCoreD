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

/** Help previews for the Wii U options. What works as on another console shows the same picture as there. */
internal val wiiUPreviews: List<Pair<Int, CustomPreview>> by lazy {
    val same = (dolphinPreviews + dolphinSysPreviews + handheldPreviews + controlsPreviews + retroPreviews).toMap()
    fun like(help: Int) = same.getValue(help)
    val auto = R.string.settings_aspect_ratio_auto
    listOf(
        R.string.core_option_help_wiiu_resolution to like(R.string.core_option_help_resolution).labeled(labelText = previewTexts("1x", "3x")),
        R.string.core_option_help_wiiu_aspect_ratio to CustomPreview(wiiUAspect, usesScene = true,
            layout = PreviewLayout.SideBySide, labels = auto to R.string.settings_core_choice_stretch),
        R.string.core_option_help_wiiu_main_screen to CustomPreview(wiiUMainScreen, usesScene = true,
            layout = PreviewLayout.SideBySide, labelText = previewTexts("TV", "GamePad")),
        R.string.core_option_help_wiiu_upscale_filter to like(R.string.core_option_help_texture_filtering),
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
        R.string.core_option_help_wiiu_motion to like(R.string.settings_help_gyro_mode).labeled(labels = OFF_ON),
        R.string.core_option_help_wiiu_rumble to like(R.string.settings_help_pad_vibration)
    )
}
