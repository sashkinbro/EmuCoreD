// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.net.Uri

/**
 * Per-camera configuration for the 3DS cameras. A slot shows a still image that
 * the user has chosen. [CoreConfig] tells the core which slots have one, and
 * [StillImageCameraHelper] gives it the pixels when a game opens the camera.
 */
object CameraSettingsStore {
    const val SLOT_OUTER_RIGHT = 0
    const val SLOT_INNER = 1
    const val SLOT_OUTER_LEFT = 2

    const val FLIP_NONE = 0
    const val FLIP_HORIZONTAL = 1
    const val FLIP_VERTICAL = 2
    const val FLIP_REVERSE = 3

    /** The core knows a picture by this name and the number of its slot, never by a path. */
    private const val SLOT_PATH = "camera-slot-"
    private val CORE_NAMES = listOf("outer_right", "inner", "outer_left")

    @Volatile
    private var appContext: Context? = null

    fun initialize(context: Context) {
        appContext = context.applicationContext
    }

    data class CameraConfig(
        val enabled: Boolean = false,
        val imagePath: String? = null,
        val flip: Int = FLIP_NONE,
    )

    private const val PREFS_NAME = "camera_settings"

    fun config(context: Context, slot: Int): CameraConfig {
        val prefs = prefs(context)
        return CameraConfig(
            enabled = prefs.getBoolean("slot$slot.enabled", false),
            imagePath = prefs.getString("slot$slot.path", null),
            flip = prefs.getInt("slot$slot.flip", FLIP_NONE).coerceIn(FLIP_NONE, FLIP_REVERSE),
        )
    }

    fun setConfig(context: Context, slot: Int, config: CameraConfig) {
        prefs(context).edit()
            .putBoolean("slot$slot.enabled", config.enabled)
            .putString("slot$slot.path", config.imagePath)
            .putInt("slot$slot.flip", config.flip.coerceIn(FLIP_NONE, FLIP_REVERSE))
            .apply()
    }

    /** The [Camera] section of the core's config: a chosen picture, or an empty camera. */
    fun coreValues(configs: List<CameraConfig>): Map<String, String> = buildMap {
        CORE_NAMES.forEachIndexed { slot, name ->
            val config = configs.getOrNull(slot)
            val shown = config != null && config.enabled && !config.imagePath.isNullOrBlank()
            put("camera_${name}_name", if (shown) "image" else "blank")
            put("camera_${name}_config", if (shown) SLOT_PATH + slot else "")
            put("camera_${name}_flip", (if (shown) config.flip else FLIP_NONE).toString())
        }
    }

    fun coreValues(): Map<String, String> {
        val context = appContext ?: return emptyMap()
        return coreValues((SLOT_OUTER_RIGHT..SLOT_OUTER_LEFT).map { config(context, it) })
    }

    /** The slot the core asks a picture for, or null when [path] is a file. */
    fun slotOf(path: String): Int? =
        path.removePrefix(SLOT_PATH).takeIf { it != path }?.toIntOrNull()?.takeIf { it in CORE_NAMES.indices }

    /** The picture of [slot], cut to the proportions the game asks for. */
    fun picture(slot: Int, width: Int, height: Int): Bitmap? {
        val context = appContext ?: return null
        val path = config(context, slot).imagePath?.takeIf(String::isNotBlank) ?: return null
        return runCatching {
            val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            decode(context, path, bounds)
            val options = BitmapFactory.Options().apply {
                inSampleSize = sampleSize(bounds.outWidth, bounds.outHeight, width, height)
                inPreferredConfig = Bitmap.Config.ARGB_8888
            }
            val whole = decode(context, path, options) ?: return null
            Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888).also { target ->
                val scale = maxOf(width.toFloat() / whole.width, height.toFloat() / whole.height)
                val left = (width - whole.width * scale) / 2
                val top = (height - whole.height * scale) / 2
                Canvas(target).drawBitmap(
                    whole, null,
                    RectF(left, top, left + whole.width * scale, top + whole.height * scale),
                    Paint(Paint.FILTER_BITMAP_FLAG)
                )
            }
        }.getOrNull()
    }

    /** The largest power of two that leaves at least the wanted size, so a photo doesn't fill the memory. */
    fun sampleSize(width: Int, height: Int, wantedWidth: Int, wantedHeight: Int): Int {
        var size = 1
        while (width / (size * 2) >= wantedWidth && height / (size * 2) >= wantedHeight) size *= 2
        return size
    }

    private fun decode(context: Context, path: String, options: BitmapFactory.Options): Bitmap? =
        if (path.startsWith("content://")) {
            context.contentResolver.openInputStream(Uri.parse(path))
                ?.use { BitmapFactory.decodeStream(it, null, options) }
        } else {
            BitmapFactory.decodeFile(path, options)
        }

    private fun prefs(context: Context) =
        context.applicationContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
}
