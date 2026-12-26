// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.onboarding

import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RadialGradient
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas as ComposeCanvas
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.luminance
import androidx.compose.ui.graphics.drawscope.drawIntoCanvas
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin

/** The animated picture at the top of an onboarding page. */
internal enum class OnboardingScene { Media, Cores, Games, Pro }

/**
 * How wide an onboarding page's content may grow: a phone column on phones, most of the screen on tablets, so
 * the picture and texts scale with the screen instead of staying phone-sized in the middle of a tablet.
 */
@Composable
internal fun onboardingContentMaxWidth(): Dp {
    val width = LocalConfiguration.current.screenWidthDp
    return if (width >= 600) min(width * 0.8f, 720f).dp else 480.dp
}

/**
 * A small looping animation that shows what an onboarding page is about, drawn in code like the setting
 * help previews. [compact] is for pages that have cards under the picture, so it takes less height there.
 */
@Composable
internal fun OnboardingSceneCard(
    scene: OnboardingScene,
    modifier: Modifier = Modifier,
    compact: Boolean = false,
    /** A size worked out by the caller (the landscape column); skips the screen-share cap. */
    exactWidth: Dp? = null
) {
    var time by remember { mutableFloatStateOf(0f) }
    LaunchedEffect(scene) {
        val start = withFrameNanos { it }
        while (true) {
            withFrameNanos { now -> time = (now - start) / 1_000_000_000f }
        }
    }
    val primary = MaterialTheme.colorScheme.primary.toArgb()
    val tertiary = MaterialTheme.colorScheme.tertiary.toArgb()
    val renderer = remember(scene) { OnboardingSceneRenderer(scene) }
    val configuration = LocalConfiguration.current
    val aspect = if (compact) 2f else 16f / 10f
    // Keep the picture inside a share of the screen height, so a short landscape window never loses the title.
    // In landscape the full-size picture has the left column to itself (the title sits on the right), while
    // a compact one shares it with the title.
    val landscape = configuration.screenWidthDp > configuration.screenHeightDp
    val share = when {
        landscape && compact -> 0.52f
        landscape -> 0.62f
        compact -> 0.2f
        else -> 0.3f
    }
    // No fixed size: the picture follows the screen, so a tablet gets a big picture, not a phone-sized one.
    val cap = if (landscape) configuration.screenWidthDp * 0.45f else configuration.screenWidthDp - 48f
    val maxWidth: Dp = min(cap, configuration.screenHeightDp * share * aspect).dp
    val shape = RoundedCornerShape(24.dp)
    // Light themes get a light stage (backdrops, routes, sparkles); devices and screens stay dark, like real ones.
    val light = MaterialTheme.colorScheme.background.luminance() > 0.5f
    Surface(
        // The cap goes first: a fillMaxWidth from the caller would otherwise pin the width and the cap would do nothing.
        modifier = (if (exactWidth != null) Modifier.width(exactWidth) else Modifier.widthIn(max = maxWidth)).then(modifier),
        shape = shape,
        color = if (light) MaterialTheme.colorScheme.surface else Color.Black,
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.primary.copy(alpha = if (light) 0.25f else 0.35f))
    ) {
        ComposeCanvas(
            Modifier
                .fillMaxWidth()
                .aspectRatio(aspect)
                .clip(shape)
        ) {
            val t = time
            drawIntoCanvas { canvas ->
                renderer.draw(canvas.nativeCanvas, size.width, size.height, t, density, primary, tertiary, light)
            }
        }
    }
}

private class OnboardingSceneRenderer(private val scene: OnboardingScene) {
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val stroke = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND; strokeJoin = Paint.Join.ROUND }
    private val text = Paint(Paint.ANTI_ALIAS_FLAG).apply { typeface = Typeface.create(Typeface.DEFAULT, Typeface.BOLD); textAlign = Paint.Align.CENTER }
    private val path = Path()
    private val path2 = Path()
    private val rect = RectF()
    private var d = 1f
    private var light = false

    fun draw(c: Canvas, w: Float, h: Float, t: Float, density: Float, primary: Int, tertiary: Int, light: Boolean = false) {
        d = density
        this.light = light
        when (scene) {
            OnboardingScene.Media -> media(c, w, h, t, primary, tertiary)
            OnboardingScene.Cores -> cores(c, w, h, t, primary, tertiary)
            OnboardingScene.Games -> games(c, w, h, t, primary)
            OnboardingScene.Pro -> pro(c, w, h, t, primary)
        }
    }

    // ---- shared bits ----

    /** Marks drawn straight on the stage: white on the dark stage, deep slate on the light one. */
    private fun ink(alpha: Float): Int = withAlpha(if (light) 0xFF334155.toInt() else 0xFFFFFFFF.toInt(), alpha)

    private fun backdrop(c: Canvas, w: Float, h: Float, accent: Int) {
        fill.color = 0xFF000000.toInt()
        fill.shader = if (light) {
            LinearGradient(0f, 0f, 0f, h, mix(0xFFF8FAFD.toInt(), accent, 0.10f), 0xFFE6ECF4.toInt(), Shader.TileMode.CLAMP)
        } else {
            LinearGradient(0f, 0f, 0f, h, mix(0xFF0B0E16.toInt(), accent, 0.22f), 0xFF06070B.toInt(), Shader.TileMode.CLAMP)
        }
        c.drawRect(0f, 0f, w, h, fill)
        fill.color = 0xFF000000.toInt()
        fill.shader = RadialGradient(w * 0.5f, h * 0.35f, max(w, h) * 0.6f, withAlpha(accent, if (light) 0.16f else 0.28f), 0, Shader.TileMode.CLAMP)
        c.drawRect(0f, 0f, w, h, fill)
        fill.shader = null
    }

    private fun star(p: Path, cx: Float, cy: Float, outer: Float, inner: Float, points: Int, rot: Float) {
        p.reset()
        for (i in 0 until points * 2) {
            val r = if (i % 2 == 0) outer else inner
            val a = rot - PI.toFloat() / 2 + i * PI.toFloat() / points
            val x = cx + cos(a) * r
            val y = cy + sin(a) * r
            if (i == 0) p.moveTo(x, y) else p.lineTo(x, y)
        }
        p.close()
    }

    private fun sparkle(c: Canvas, cx: Float, cy: Float, r: Float, color: Int) {
        star(path2, cx, cy, r, r * 0.28f, 4, 0f)
        // A white sparkle would vanish on the light stage; it becomes a slate one with the same alpha.
        fill.color = if (light && (color and 0xFFFFFF) == 0xFFFFFF) ink(((color ushr 24) and 0xFF) / 255f) else color
        c.drawPath(path2, fill)
    }

    // ---- Media: a cartridge, a disc, a dual-screen handheld and a motion remote appear in turn and dock into the phone ----

    private val mediaColors = intArrayOf(0xFFF87171.toInt(), 0xFF22D3EE.toInt(), 0xFF4ADE80.toInt(), 0xFFFACC15.toInt())

    /**
     * One piece of media, centred at [x],[y], [s] is its half size. [stage] is true for a piece drawn on the stage
     * itself (not inside the phone), where pale bodies get an outline on a light stage.
     */
    private fun medium(c: Canvas, kind: Int, x: Float, y: Float, s: Float, a: Float, t: Float, stage: Boolean = false) {
        if (a <= 0.01f) return
        when (kind) {
            0 -> { // cartridge with a label
                rrect(c, x - s * 0.8f, y - s, x + s * 0.8f, y + s, s * 0.14f, withAlpha(0xFF3B4254.toInt(), a))
                rrect(c, x - s * 0.8f, y - s, x + s * 0.8f, y - s * 0.62f, s * 0.1f, withAlpha(0xFF272C3A.toInt(), a))
                stroke.shader = null
                stroke.color = withAlpha(0xFF566078.toInt(), a)
                stroke.strokeWidth = 1f * d
                for (k in 0 until 3) {
                    val gx = x - s * 0.4f + k * s * 0.4f
                    c.drawLine(gx, y - s * 0.93f, gx, y - s * 0.7f, stroke)
                }
                rrect(c, x - s * 0.58f, y - s * 0.5f, x + s * 0.58f, y + s * 0.38f, s * 0.08f, withAlpha(mediaColors[0], a))
                fill.color = withAlpha(0xFFFFFFFF.toInt(), a * 0.85f)
                c.drawCircle(x - s * 0.28f, y - s * 0.18f, s * 0.14f, fill)
                rrect(c, x - s * 0.05f, y - s * 0.28f, x + s * 0.4f, y - s * 0.18f, s * 0.04f, withAlpha(0xFFFFFFFF.toInt(), a * 0.7f))
                rrect(c, x - s * 0.05f, y - s * 0.08f, x + s * 0.3f, y + s * 0.02f, s * 0.04f, withAlpha(0xFFFFFFFF.toInt(), a * 0.45f))
                rrect(c, x - s * 0.5f, y + s * 0.68f, x + s * 0.5f, y + s * 0.9f, s * 0.04f, withAlpha(0xFFD4A94A.toInt(), a))
            }
            1 -> { // optical disc
                fill.shader = null
                fill.color = withAlpha(0xFFCBD5E1.toInt(), a)
                c.drawCircle(x, y, s, fill)
                if (light && stage) {
                    stroke.shader = null
                    stroke.color = withAlpha(0xFF64748B.toInt(), a)
                    stroke.strokeWidth = 1.2f * d
                    c.drawCircle(x, y, s, stroke)
                }
                rect.set(x - s * 0.82f, y - s * 0.82f, x + s * 0.82f, y + s * 0.82f)
                fill.color = withAlpha(mediaColors[1], a * 0.55f)
                c.drawArc(rect, t * 90f, 70f, true, fill)
                c.drawArc(rect, t * 90f + 180f, 70f, true, fill)
                stroke.shader = null
                stroke.color = withAlpha(0xFFFFFFFF.toInt(), a * 0.5f)
                stroke.strokeWidth = 1f * d
                c.drawCircle(x, y, s * 0.62f, stroke)
                c.drawCircle(x, y, s * 0.42f, stroke)
                fill.color = withAlpha(0xFF0B1220.toInt(), a)
                c.drawCircle(x, y, s * 0.2f, fill)
                fill.color = withAlpha(0xFFFFFFFF.toInt(), a * 0.8f)
                c.drawCircle(x - s * 0.5f, y - s * 0.55f, s * 0.07f, fill)
            }
            2 -> { // dual-screen handheld, opened
                rrect(c, x - s * 0.75f, y - s, x + s * 0.75f, y - s * 0.06f, s * 0.14f, withAlpha(0xFFD1D5DB.toInt(), a))
                rrect(c, x - s * 0.75f, y + s * 0.06f, x + s * 0.75f, y + s, s * 0.14f, withAlpha(0xFFD1D5DB.toInt(), a))
                if (light && stage) {
                    outline(c, x - s * 0.75f, y - s, x + s * 0.75f, y - s * 0.06f, s * 0.14f, withAlpha(0xFF64748B.toInt(), a), 1.2f * d)
                    outline(c, x - s * 0.75f, y + s * 0.06f, x + s * 0.75f, y + s, s * 0.14f, withAlpha(0xFF64748B.toInt(), a), 1.2f * d)
                }
                rrect(c, x - s * 0.58f, y - s * 0.84f, x + s * 0.58f, y - s * 0.22f, s * 0.06f, withAlpha(0xFF0B1220.toInt(), a))
                rrect(c, x - s * 0.58f, y + s * 0.22f, x + s * 0.58f, y + s * 0.84f, s * 0.06f, withAlpha(0xFF0B1220.toInt(), a))
                rrect(c, x - s * 0.52f, y - s * 0.78f, x + s * 0.52f, y - s * 0.28f, s * 0.04f, withAlpha(mediaColors[2], a * (0.35f + 0.15f * sin(t * 3f))))
                fill.color = withAlpha(0xFFFFFFFF.toInt(), a * 0.9f)
                c.drawCircle(x + sin(t * 2.2f) * s * 0.3f, y + s * 0.53f + cos(t * 1.7f) * s * 0.1f, s * 0.07f, fill)
            }
            else -> { // motion remote
                c.save()
                c.rotate(-24f, x, y)
                rrect(c, x - s * 0.3f, y - s, x + s * 0.3f, y + s, s * 0.14f, withAlpha(0xFFE5E7EB.toInt(), a))
                if (light && stage) outline(c, x - s * 0.3f, y - s, x + s * 0.3f, y + s, s * 0.14f, withAlpha(0xFF64748B.toInt(), a), 1.2f * d)
                fill.color = withAlpha(mediaColors[3], a)
                c.drawCircle(x, y - s * 0.55f, s * 0.13f, fill)
                fill.color = withAlpha(0xFF475569.toInt(), a)
                c.drawCircle(x, y - s * 0.15f, s * 0.1f, fill)
                rrect(c, x - s * 0.12f, y + s * 0.1f, x + s * 0.12f, y + s * 0.2f, s * 0.04f, withAlpha(0xFF475569.toInt(), a))
                rrect(c, x - s * 0.12f, y + s * 0.3f, x + s * 0.12f, y + s * 0.4f, s * 0.04f, withAlpha(0xFF475569.toInt(), a))
                fill.color = withAlpha(0xFF38BDF8.toInt(), a)
                c.drawCircle(x, y + s * 0.7f, s * 0.07f, fill)
                c.restore()
                stroke.shader = null
                stroke.color = withAlpha(if (light && stage) 0xFF334155.toInt() else 0xFFFFFFFF.toInt(), a * 0.35f * (0.5f + 0.5f * sin(t * 4f)))
                stroke.strokeWidth = 1.2f * d
                rect.set(x - s * 0.45f, y - s * 1.4f, x + s * 0.45f, y - s * 0.5f)
                c.drawArc(rect, 215f, 110f, false, stroke)
                rect.set(x - s * 0.7f, y - s * 1.6f, x + s * 0.7f, y - s * 0.3f)
                c.drawArc(rect, 215f, 110f, false, stroke)
            }
        }
    }

    private fun media(c: Canvas, w: Float, h: Float, t: Float, accent: Int, second: Int) {
        backdrop(c, w, h, accent)
        val u = h
        val period = 8f
        val p = (t % period) / period
        val cx = w / 2
        val cy = u * 0.5f
        val slotDx = floatArrayOf(-0.6f, 0.6f, 0.6f, -0.6f)
        val slotDy = floatArrayOf(-0.27f, -0.27f, 0.27f, 0.27f)
        val qs = FloatArray(4) { k -> (p - (0.06f + 0.2f * k)) / 0.2f }
        val fade = 1f - ease(clamp01((p - 0.9f) / 0.08f))
        // Floor glow under the phone.
        glowAt(c, cx, cy + u * 0.3f, u * 0.7f, accent, 0.2f)
        // Dotted links from each waiting piece to the phone.
        for (k in 0 until 4) {
            val q = qs[k]
            val appear = ease(clamp01(q / 0.25f))
            val fly = ease(clamp01((q - 0.5f) / 0.3f))
            val sx = cx + slotDx[k] * u
            val sy = cy + slotDy[k] * u
            if (appear > 0f && fly < 1f && q < 1f) {
                fill.shader = null
                for (i in 0 until 7) {
                    val f = ((i + t * 1.6f) % 7f) / 7f
                    fill.color = withAlpha(mediaColors[k], 0.4f * appear * (1f - fly) * (1f - f))
                    c.drawCircle(lerp(sx, cx, f * 0.8f), lerp(sy, cy, f * 0.8f), 1.6f * d, fill)
                }
            }
        }
        // Phone.
        val pw = u * 0.8f
        val ph = u * 0.45f
        val active = FloatArray(4) { k ->
            val gin = clamp01((qs[k] - 0.8f) / 0.2f)
            val gout = if (k < 3) clamp01((qs[k + 1] - 0.8f) / 0.2f) else 1f - fade
            gin * (1f - gout)
        }
        var tint = 0f
        for (k in 0 until 4) tint += active[k]
        rrect(c, cx - pw / 2, cy - ph / 2, cx + pw / 2, cy + ph / 2, 12 * d, 0xFF0B0D12.toInt())
        outline(c, cx - pw / 2, cy - ph / 2, cx + pw / 2, cy + ph / 2, 12 * d, 0x55FFFFFF, 1.5f * d)
        val inset = 4 * d
        rect.set(cx - pw / 2 + inset, cy - ph / 2 + inset, cx + pw / 2 - inset, cy + ph / 2 - inset)
        c.save()
        path2.reset()
        path2.addRoundRect(rect, 9 * d, 9 * d, Path.Direction.CW)
        c.clipPath(path2)
        fill.color = 0xFF000000.toInt()
        fill.shader = LinearGradient(rect.left, rect.top, rect.right, rect.bottom, mix(0xFF0B1022.toInt(), accent, 0.4f), mix(0xFF0A0F1A.toInt(), second, 0.25f), Shader.TileMode.CLAMP)
        c.drawRect(rect, fill)
        fill.shader = null
        for (k in 0 until 4) glowAt(c, cx, cy, ph * 0.9f, mediaColors[k], 0.4f * active[k])
        // Idle ring while nothing is docked.
        val idle = (1f - clamp01(tint)) * 0.5f
        stroke.shader = null
        stroke.color = withAlpha(0xFFFFFFFF.toInt(), idle)
        stroke.strokeWidth = 2f * d
        c.drawCircle(cx, cy, ph * 0.16f * (1f + 0.06f * sin(t * 3f)), stroke)
        for (k in 0 until 4) medium(c, k, cx, cy, ph * 0.26f, active[k], t)
        // Ripple when something docks.
        for (k in 0 until 4) {
            val q = qs[k]
            if (q in 0.78f..1.2f) {
                val f = clamp01((q - 0.78f) / 0.42f)
                stroke.color = withAlpha(mediaColors[k], (1f - f) * 0.9f)
                stroke.strokeWidth = 2.5f * d
                c.drawCircle(cx, cy, ph * (0.2f + 0.9f * f), stroke)
            }
        }
        c.restore()
        fill.color = 0xFF000000.toInt()
        fill.shader = LinearGradient(rect.left, rect.top, rect.left + rect.width() * 0.5f, rect.bottom, 0x1FFFFFFF, 0, Shader.TileMode.CLAMP)
        c.drawRoundRect(rect, 9 * d, 9 * d, fill)
        fill.shader = null
        // The pieces themselves.
        for (k in 0 until 4) {
            val q = qs[k]
            if (q <= 0f || q >= 1f) continue
            val appear = ease(clamp01(q / 0.25f))
            val fly = ease(clamp01((q - 0.5f) / 0.3f))
            val sx = cx + slotDx[k] * u
            val sy = cy + slotDy[k] * u + sin(t * 3f + k) * u * 0.012f * (1f - fly)
            val x = lerp(sx, cx, fly)
            val y = lerp(sy, cy, fly)
            val size = u * 0.105f * (0.6f + 0.4f * appear) * (1f - 0.5f * fly)
            glowAt(c, x, y, size * 2f, mediaColors[k], 0.25f * appear * (1f - fly))
            medium(c, k, x, y, size, appear * (1f - fly), t, stage = fly < 0.6f)
        }
    }

    // ---- Cores: nine console glyphs light up one after another, linked by traces to an ARM64 chip, a VK badge beside it ----

    private fun glyph(c: Canvas, kind: Int, x: Float, y: Float, s: Float, color: Int) {
        fill.shader = null
        fill.color = color
        val dark = 0x73000000
        when (kind) {
            0 -> { // home console
                rrect(c, x - s, y - s * 0.55f, x + s, y + s * 0.55f, s * 0.2f, color)
                rrect(c, x - s * 0.7f, y - s * 0.2f, x + s * 0.7f, y - s * 0.05f, s * 0.05f, dark)
                fill.color = dark
                c.drawCircle(x + s * 0.6f, y + s * 0.3f, s * 0.1f, fill)
            }
            1 -> { // gamepad
                rrect(c, x - s, y - s * 0.45f, x + s, y + s * 0.45f, s * 0.45f, color)
                rrect(c, x - s * 0.6f, y - s * 0.07f, x - s * 0.2f, y + s * 0.07f, s * 0.03f, dark)
                rrect(c, x - s * 0.47f, y - s * 0.2f, x - s * 0.33f, y + s * 0.2f, s * 0.03f, dark)
                fill.color = dark
                c.drawCircle(x + s * 0.3f, y, s * 0.09f, fill)
                c.drawCircle(x + s * 0.58f, y - s * 0.1f, s * 0.09f, fill)
            }
            2 -> { // cartridge
                rrect(c, x - s * 0.6f, y - s, x + s * 0.6f, y + s, s * 0.12f, color)
                rrect(c, x - s * 0.4f, y - s, x + s * 0.4f, y - s * 0.55f, s * 0.06f, dark)
                rrect(c, x - s * 0.4f, y - s * 0.3f, x + s * 0.4f, y + s * 0.5f, s * 0.06f, 0x40FFFFFF)
            }
            3 -> { // dual screen
                rrect(c, x - s * 0.7f, y - s, x + s * 0.7f, y - s * 0.08f, s * 0.14f, color)
                rrect(c, x - s * 0.7f, y + s * 0.08f, x + s * 0.7f, y + s, s * 0.14f, color)
                rrect(c, x - s * 0.5f, y - s * 0.8f, x + s * 0.5f, y - s * 0.25f, s * 0.05f, dark)
                rrect(c, x - s * 0.5f, y + s * 0.25f, x + s * 0.5f, y + s * 0.8f, s * 0.05f, dark)
            }
            4 -> { // handheld
                rrect(c, x - s, y - s * 0.6f, x + s, y + s * 0.6f, s * 0.25f, color)
                rrect(c, x - s * 0.5f, y - s * 0.4f, x + s * 0.5f, y + s * 0.4f, s * 0.06f, dark)
                fill.color = dark
                c.drawCircle(x - s * 0.76f, y, s * 0.1f, fill)
                c.drawCircle(x + s * 0.76f, y, s * 0.1f, fill)
            }
            5 -> { // disc
                c.drawCircle(x, y, s, fill)
                fill.color = dark
                c.drawCircle(x, y, s * 0.25f, fill)
                stroke.shader = null
                stroke.color = 0x40FFFFFF
                stroke.strokeWidth = 1f * d
                c.drawCircle(x, y, s * 0.6f, stroke)
            }
            6 -> { // remote
                rrect(c, x - s * 0.3f, y - s, x + s * 0.3f, y + s, s * 0.12f, color)
                fill.color = dark
                c.drawCircle(x, y - s * 0.55f, s * 0.12f, fill)
                rrect(c, x - s * 0.12f, y - s * 0.1f, x + s * 0.12f, y, s * 0.03f, dark)
                rrect(c, x - s * 0.12f, y + s * 0.2f, x + s * 0.12f, y + s * 0.3f, s * 0.03f, dark)
            }
            7 -> { // compact cube console
                rrect(c, x - s * 0.8f, y - s * 0.7f, x + s * 0.8f, y + s * 0.8f, s * 0.2f, color)
                fill.color = dark
                c.drawCircle(x, y + s * 0.05f, s * 0.35f, fill)
                rrect(c, x - s * 0.3f, y - s * 0.92f, x + s * 0.3f, y - s * 0.7f, s * 0.08f, color)
            }
            else -> { // folding handheld
                rrect(c, x - s, y - s * 0.8f, x + s, y - s * 0.04f, s * 0.14f, color)
                rrect(c, x - s, y + s * 0.04f, x + s, y + s * 0.65f, s * 0.14f, color)
                rrect(c, x - s * 0.7f, y - s * 0.65f, x + s * 0.7f, y - s * 0.15f, s * 0.05f, dark)
                fill.color = dark
                for (k in 0 until 5) c.drawCircle(x - s * 0.6f + k * s * 0.3f, y + s * 0.35f, s * 0.07f, fill)
            }
        }
    }

    private fun cores(c: Canvas, w: Float, h: Float, t: Float, accent: Int, second: Int) {
        backdrop(c, w, h, accent)
        val u = h
        val period = 7f
        val p = (t % period) / period
        val tile = 0.2f * u
        val gap = 0.035f * u
        val gx = 0.1f * u
        val gy = 0.16f * u
        val chipX = 1.17f * u
        val chipY = 0.5f * u
        val half = 0.16f * u
        val busX = gx + 3 * tile + 2 * gap + 0.1f * u
        val off = 1f - ease(clamp01((p - 0.88f) / 0.1f))
        val lit = FloatArray(9) { i -> ease(clamp01((p - 0.05f - i * 0.075f) / 0.08f)) * off }
        var total = 0f
        for (i in 0 until 9) total += lit[i]
        val load = total / 9f
        // Traces and the pulses running along them.
        for (i in 0 until 9) {
            val r = i / 3
            val col = i % 3
            val tx = gx + col * (tile + gap) + tile / 2
            val ty = gy + r * (tile + gap) + tile / 2
            val py = chipY + (r - 1) * 0.07f * u
            val tr = floatArrayOf(tx, ty, busX + col * 0.012f * u, ty, busX + col * 0.012f * u, py, chipX - half - 0.03f * u, py)
            path.reset()
            path.moveTo(tr[0], tr[1])
            var j = 2
            while (j < tr.size) { path.lineTo(tr[j], tr[j + 1]); j += 2 }
            stroke.shader = null
            stroke.color = withAlpha(accent, 0.12f + 0.3f * lit[i])
            stroke.strokeWidth = 1.5f * d
            c.drawPath(path, stroke)
            if (lit[i] > 0.05f) {
                for (b in 0 until 2) {
                    val q = (t * 0.5f + i * 0.31f + b * 0.5f) % 1f
                    val pos = pointOn(tr, q)
                    fill.shader = null
                    fill.color = ink(lit[i])
                    c.drawCircle(pos[0], pos[1], 2f * d, fill)
                    glowAt(c, pos[0], pos[1], 6 * d, accent, 0.5f * lit[i])
                }
            }
        }
        // Chip.
        glowAt(c, chipX, chipY, half * 3f, accent, 0.15f + 0.4f * load)
        fill.shader = null
        fill.color = if (light) 0xFF8A96A6.toInt() else 0xFFB8C2CC.toInt()
        for (k in 0 until 4) {
            val o = -half + half * 2 * (k + 0.5f) / 4f
            c.drawRect(chipX + o - 1.4f * d, chipY - half - 0.03f * u, chipX + o + 1.4f * d, chipY - half, fill)
            c.drawRect(chipX + o - 1.4f * d, chipY + half, chipX + o + 1.4f * d, chipY + half + 0.03f * u, fill)
            c.drawRect(chipX - half - 0.03f * u, chipY + o - 1.4f * d, chipX - half, chipY + o + 1.4f * d, fill)
            c.drawRect(chipX + half, chipY + o - 1.4f * d, chipX + half + 0.03f * u, chipY + o + 1.4f * d, fill)
        }
        rrectGrad(c, chipX - half, chipY - half, chipX + half, chipY + half, 6 * d, mix(0xFF2A2F3A.toInt(), accent, 0.15f * load), 0xFF14171E.toInt())
        outline(c, chipX - half, chipY - half, chipX + half, chipY + half, 6 * d, withAlpha(accent, 0.4f + 0.5f * load), 1.4f * d)
        text.color = withAlpha(0xFFFFFFFF.toInt(), 0.65f + 0.35f * load)
        text.textSize = 0.062f * u
        c.drawText("ARM64", chipX, chipY + 0.022f * u, text)
        // VK badge beside the chip.
        val bx = 1.46f * u
        val pulse = 0.5f + 0.5f * sin(t * 3.2f)
        stroke.color = withAlpha(accent, 0.35f)
        stroke.strokeWidth = 1.2f * d
        c.drawLine(chipX + half + 0.03f * u, chipY, bx - 0.075f * u, chipY, stroke)
        glowAt(c, bx, chipY, 0.15f * u, accent, 0.2f + 0.3f * pulse)
        val bs = 1f + 0.06f * pulse
        rrect(c, bx - 0.075f * u * bs, chipY - 0.05f * u * bs, bx + 0.075f * u * bs, chipY + 0.05f * u * bs, 6 * d, mix(0xFF16202C.toInt(), accent, 0.35f + 0.3f * pulse))
        outline(c, bx - 0.075f * u * bs, chipY - 0.05f * u * bs, bx + 0.075f * u * bs, chipY + 0.05f * u * bs, 6 * d, withAlpha(0xFFFFFFFF.toInt(), 0.5f + 0.4f * pulse), 1.2f * d)
        text.color = 0xFFFFFFFF.toInt()
        text.textSize = 0.058f * u
        c.drawText("VK", bx, chipY + 0.02f * u, text)
        // Tiles.
        for (i in 0 until 9) {
            val r = i / 3
            val col = i % 3
            val l = gx + col * (tile + gap)
            val tp = gy + r * (tile + gap)
            val a = lit[i]
            val flash = if (p > 0.05f + i * 0.075f && p < 0.05f + i * 0.075f + 0.1f) sin(clamp01((p - 0.05f - i * 0.075f) / 0.1f) * PI.toFloat()) else 0f
            glowAt(c, l + tile / 2, tp + tile / 2, tile * 0.9f, accent, 0.35f * flash + 0.12f * a)
            rrectGrad(c, l, tp, l + tile, tp + tile, 0.035f * u, mix(0xFF141B27.toInt(), accent, 0.1f + 0.3f * a), mix(0xFF0C1119.toInt(), accent, 0.04f + 0.12f * a))
            outline(c, l, tp, l + tile, tp + tile, 0.035f * u, mix(0xFF2A3342.toInt(), accent, 0.2f + 0.8f * a), 1.2f * d)
            glyph(c, i, l + tile / 2, tp + tile / 2, tile * 0.3f, mix(0xFF566073.toInt(), 0xFFFFFFFF.toInt(), a))
        }
    }

    // ---- Games: mixed cartridges and cases shuffle into a grid, a favourite lifts and gets its heart ----

    private fun gameItem(c: Canvas, type: Int, col: Int, a: Float) {
        val u = d
        when (type) {
            0 -> { // cartridge with a label
                val w = 0.17f * itemUnit
                val hh = 0.24f * itemUnit
                rrect(c, -w / 2, -hh, w / 2, 0f, w * 0.1f, withAlpha(0xFF353C4D.toInt(), a))
                rrect(c, -w / 2, -hh, w / 2, -hh * 0.8f, w * 0.08f, withAlpha(0xFF272C3A.toInt(), a))
                stroke.shader = null
                stroke.color = withAlpha(0xFF566078.toInt(), a)
                stroke.strokeWidth = 1f * u
                for (k in 0 until 3) c.drawLine(-w * 0.2f + k * w * 0.2f, -hh * 0.97f, -w * 0.2f + k * w * 0.2f, -hh * 0.84f, stroke)
                rrect(c, -w * 0.38f, -hh * 0.72f, w * 0.38f, -hh * 0.22f, w * 0.05f, withAlpha(col, a))
                fill.color = withAlpha(0xFFFFFFFF.toInt(), a * 0.8f)
                c.drawCircle(-w * 0.14f, -hh * 0.55f, w * 0.07f, fill)
                rrect(c, -w * 0.02f, -hh * 0.6f, w * 0.28f, -hh * 0.52f, w * 0.02f, withAlpha(0xFFFFFFFF.toInt(), a * 0.6f))
                rrect(c, -w * 0.3f, -hh * 0.09f, w * 0.3f, -hh * 0.02f, w * 0.02f, withAlpha(0xFFD4A94A.toInt(), a))
            }
            1 -> { // small square disc case
                val w = 0.21f * itemUnit
                val hh = 0.21f * itemUnit
                rrect(c, -w / 2, -hh, w / 2, 0f, w * 0.05f, withAlpha(mix(col, 0xFF0A0F18.toInt(), 0.45f), a))
                rrect(c, -w / 2, -hh, -w / 2 + w * 0.09f, 0f, w * 0.03f, withAlpha(0xFF0A0F18.toInt(), a * 0.6f))
                rrect(c, -w / 2 + w * 0.09f, -hh, w / 2, -hh * 0.86f, w * 0.03f, withAlpha(col, a))
                fill.color = withAlpha(0xFFE5E7EB.toInt(), a * 0.9f)
                c.drawCircle(w * 0.04f, -hh * 0.45f, w * 0.27f, fill)
                fill.color = withAlpha(col, a * 0.6f)
                c.drawCircle(w * 0.04f, -hh * 0.45f, w * 0.17f, fill)
                fill.color = withAlpha(0xFF0A0F18.toInt(), a)
                c.drawCircle(w * 0.04f, -hh * 0.45f, w * 0.05f, fill)
            }
            else -> { // narrow handheld game case
                val w = 0.14f * itemUnit
                val hh = 0.27f * itemUnit
                rrect(c, -w / 2, -hh, w / 2, 0f, w * 0.1f, withAlpha(0xFF161C28.toInt(), a))
                rrect(c, -w / 2, -hh, w / 2, -hh * 0.78f, w * 0.1f, withAlpha(col, a))
                rrect(c, -w * 0.38f, -hh * 0.7f, w * 0.38f, -hh * 0.2f, w * 0.06f, withAlpha(mix(col, 0xFF0A0F18.toInt(), 0.6f), a))
                path.reset()
                path.moveTo(-w * 0.1f, -hh * 0.58f)
                path.lineTo(w * 0.16f, -hh * 0.45f)
                path.lineTo(-w * 0.1f, -hh * 0.32f)
                path.close()
                fill.color = withAlpha(0xFFFFFFFF.toInt(), a * 0.85f)
                c.drawPath(path, fill)
                rrect(c, -w * 0.3f, -hh * 0.12f, w * 0.3f, -hh * 0.07f, w * 0.02f, withAlpha(0xFFFFFFFF.toInt(), a * 0.5f))
            }
        }
    }

    private var itemUnit = 1f

    private fun games(c: Canvas, w: Float, h: Float, t: Float, accent: Int) {
        backdrop(c, w, h, accent)
        val u = h
        itemUnit = u * 1.15f
        val period = 8f
        val p = (t % period) / period
        val cols = 6
        val rows = 2
        val cellW = 0.245f * u
        val cellH = 0.37f * u
        val gx = (w - cols * cellW) / 2
        val gy = 0.12f * u
        val leave = ease(clamp01((p - 0.9f) / 0.08f))
        val favIdx = 8
        for (r in 0 until rows) {
            val yb = gy + (r + 1) * cellH
            rrect(c, gx - 0.02f * u, yb + 0.004f * u, gx + cols * cellW + 0.02f * u, yb + 0.03f * u, 0.01f * u, withAlpha(0xFF1B2230.toInt(), 1f - leave * 0.6f))
            rrect(c, gx - 0.02f * u, yb + 0.004f * u, gx + cols * cellW + 0.02f * u, yb + 0.01f * u, 0.005f * u, withAlpha(accent, 0.35f * (1f - leave)))
        }
        // The favourite's lift, and its glow behind.
        val lift = ease(clamp01((p - 0.55f) / 0.1f)) * (1f - ease(clamp01((p - 0.82f) / 0.08f)))
        for (idx in 0 until cols * rows) {
            val r = idx / cols
            val cc = idx % cols
            val start = 0.04f + idx * 0.03f
            val arrive = ease(clamp01((p - start) / 0.14f))
            val vis = arrive * (1f - leave)
            if (vis <= 0.01f) continue
            val ox = (rnd(idx) - 0.5f) * 0.9f * u * (1f - arrive)
            val oy = -(0.4f + rnd(idx + 50) * 0.5f) * u * (1f - arrive) - leave * 0.08f * u
            val rot = (rnd(idx + 9) - 0.5f) * 70f * (1f - arrive)
            val isFav = idx == favIdx
            val lf = if (isFav) lift else 0f
            val x = gx + cc * cellW + cellW / 2 + ox
            val yb = gy + (r + 1) * cellH + oy - lf * 0.06f * u
            if (isFav) glowAt(c, x, yb - 0.12f * u, 0.22f * u, accent, 0.5f * lf * (1f - leave))
            c.save()
            c.translate(x, yb)
            c.rotate(rot)
            val sc = 1f + 0.14f * lf
            c.scale(sc, sc)
            gameItem(c, (cc + r * 2) % 3, coverColors[(idx * 3 + 1) % 8], vis)
            c.restore()
            if (isFav) {
                val pop = clamp01((p - 0.62f) / 0.1f)
                if (pop > 0f && leave < 1f) {
                    val hs = 0.045f * u * ease(pop) * (1f + 0.25f * sin(pop * PI.toFloat())) * (1f - leave)
                    heart(c, x + 0.1f * u, yb - 0.33f * u, hs, 0xFFF43F5E.toInt())
                }
            }
        }
    }

    // ---- small drawing helpers ----

    private fun rrect(c: Canvas, l: Float, t: Float, r: Float, b: Float, rad: Float, color: Int) {
        rect.set(l, t, r, b)
        fill.shader = null
        fill.color = color
        c.drawRoundRect(rect, rad, rad, fill)
    }

    private fun rrectGrad(c: Canvas, l: Float, t: Float, r: Float, b: Float, rad: Float, top: Int, bottom: Int) {
        rect.set(l, t, r, b)
        fill.color = 0xFF000000.toInt()
        fill.shader = LinearGradient(0f, t, 0f, b, top, bottom, Shader.TileMode.CLAMP)
        c.drawRoundRect(rect, rad, rad, fill)
        fill.shader = null
    }

    private fun outline(c: Canvas, l: Float, t: Float, r: Float, b: Float, rad: Float, color: Int, width: Float) {
        rect.set(l, t, r, b)
        stroke.shader = null
        stroke.color = color
        stroke.strokeWidth = width
        c.drawRoundRect(rect, rad, rad, stroke)
    }

    private fun glowAt(c: Canvas, x: Float, y: Float, r: Float, color: Int, alpha: Float) {
        if (r <= 0f || alpha <= 0f) return
        fill.color = 0xFF000000.toInt()
        fill.shader = RadialGradient(x, y, r, withAlpha(color, alpha), 0, Shader.TileMode.CLAMP)
        c.drawCircle(x, y, r, fill)
        fill.shader = null
    }

    private fun rnd(i: Int): Float {
        val x = sin(i * 12.9898f + 4.1f) * 43758.547f
        return x - floor(x)
    }

    private fun lerp(a: Float, b: Float, f: Float) = a + (b - a) * f

    private fun clamp01(x: Float) = x.coerceIn(0f, 1f)

    /** A point at [q] (0..1) along a polyline given as x,y pairs, measured by length. */
    private fun pointOn(tr: FloatArray, q: Float): FloatArray {
        var total = 0f
        var j = 2
        while (j < tr.size) { total += kotlin.math.hypot(tr[j] - tr[j - 2], tr[j + 1] - tr[j - 1]); j += 2 }
        var left = q.coerceIn(0f, 1f) * total
        j = 2
        while (j < tr.size) {
            val seg = kotlin.math.hypot(tr[j] - tr[j - 2], tr[j + 1] - tr[j - 1])
            if (left <= seg || j == tr.size - 2) {
                val f = if (seg > 0f) (left / seg).coerceIn(0f, 1f) else 0f
                return floatArrayOf(tr[j - 2] + (tr[j] - tr[j - 2]) * f, tr[j - 1] + (tr[j + 1] - tr[j - 1]) * f)
            }
            left -= seg
            j += 2
        }
        return floatArrayOf(tr[tr.size - 2], tr[tr.size - 1])
    }

    private fun heart(c: Canvas, x: Float, y: Float, s: Float, color: Int) {
        path.reset()
        path.moveTo(x, y + s * 0.9f)
        path.cubicTo(x - s * 1.4f, y - s * 0.1f, x - s * 0.6f, y - s * 1.1f, x, y - s * 0.35f)
        path.cubicTo(x + s * 0.6f, y - s * 1.1f, x + s * 1.4f, y - s * 0.1f, x, y + s * 0.9f)
        path.close()
        fill.shader = null
        fill.color = color
        c.drawPath(path, fill)
        stroke.shader = null
        stroke.color = 0xFFFFFFFF.toInt()
        stroke.strokeWidth = 1.4f * d
        c.drawPath(path, stroke)
    }

    private val coverColors = intArrayOf(
        0xFFF97316.toInt(), 0xFF22D3EE.toInt(), 0xFFA3E635.toInt(), 0xFFF43F5E.toInt(),
        0xFFFACC15.toInt(), 0xFF38BDF8.toInt(), 0xFF2DD4BF.toInt(), 0xFFEF4444.toInt()
    )
    // ---- Pro: a golden star with turning rays, a shine sweeping over it and sparkles in orbit ----

    private fun pro(c: Canvas, w: Float, h: Float, t: Float, accent: Int) {
        backdrop(c, w, h, accent)
        val cx = w / 2
        val cy = h / 2
        val gold = 0xFFFFC94A.toInt()
        // Rays.
        c.save()
        c.rotate(t * 12f, cx, cy)
        fill.color = if (light) withAlpha(0xFFF59E0B.toInt(), 0.14f) else withAlpha(gold, 0.08f)
        val rayLen = max(w, h)
        for (k in 0 until 12) {
            val a = k * (PI.toFloat() / 6)
            path.reset()
            path.moveTo(cx, cy)
            path.lineTo(cx + cos(a - 0.11f) * rayLen, cy + sin(a - 0.11f) * rayLen)
            path.lineTo(cx + cos(a + 0.11f) * rayLen, cy + sin(a + 0.11f) * rayLen)
            path.close()
            c.drawPath(path, fill)
        }
        c.restore()
        fill.color = 0xFF000000.toInt()
        fill.shader = RadialGradient(cx, cy, h * 0.5f, withAlpha(gold, 0.35f), 0, Shader.TileMode.CLAMP)
        c.drawCircle(cx, cy, h * 0.5f, fill)
        fill.shader = null
        // Star.
        val pulse = 1f + 0.04f * sin(t * 2.4f)
        val r = h * 0.3f * pulse
        star(path, cx, cy, r, r * 0.46f, 5, 0f)
        fill.color = 0xFF000000.toInt()
        fill.shader = LinearGradient(cx, cy - r, cx, cy + r, 0xFFFFE08A.toInt(), 0xFFF59E0B.toInt(), Shader.TileMode.CLAMP)
        c.drawPath(path, fill)
        fill.shader = null
        stroke.color = if (light) 0xFFD97706.toInt() else 0xFFFFF3C4.toInt()
        stroke.strokeWidth = 2f * d
        c.drawPath(path, stroke)
        // Shine.
        c.save()
        c.clipPath(path)
        val sweep = ((t * 0.45f) % 1.6f) - 0.3f
        val bx = cx - r * 1.4f + sweep * r * 2.8f
        fill.color = 0xFF000000.toInt()
        fill.shader = LinearGradient(bx - r * 0.3f, 0f, bx + r * 0.3f, 0f, intArrayOf(0, 0xB3FFFFFF.toInt(), 0), null, Shader.TileMode.CLAMP)
        c.save()
        c.skew(-0.35f, 0f)
        c.drawRect(bx - r * 0.3f + cy * 0.35f, cy - r, bx + r * 0.3f + cy * 0.35f, cy + r, fill)
        c.restore()
        fill.shader = null
        c.restore()
        // Orbiting sparkles.
        for (k in 0 until 7) {
            val a = t * 0.7f + k * (2 * PI.toFloat() / 7)
            val ox = cx + cos(a) * w * 0.36f
            val oy = cy + sin(a) * h * 0.36f
            val tw = 0.5f + 0.5f * sin(t * 3f + k * 1.3f)
            sparkle(c, ox, oy, (2.5f + 3.5f * tw) * d, withAlpha(if (k % 2 == 0) gold else 0xFFFFFFFF.toInt(), 0.5f + 0.5f * tw))
        }
    }

    private fun ease(x: Float) = x * x * (3f - 2f * x)

    private fun withAlpha(color: Int, alpha: Float): Int =
        (((color ushr 24) * alpha.coerceIn(0f, 1f)).toInt() shl 24) or (color and 0xFFFFFF)

    private fun mix(a: Int, b: Int, f: Float): Int {
        fun ch(s: Int) = (((a shr s) and 0xFF) * (1f - f) + ((b shr s) and 0xFF) * f).toInt() shl s
        return (0xFF shl 24) or ch(16) or ch(8) or ch(0)
    }
}
