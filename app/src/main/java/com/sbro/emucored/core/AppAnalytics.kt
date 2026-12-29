// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core

import android.content.Context
import android.os.Bundle
import android.util.Log
import com.google.firebase.analytics.FirebaseAnalytics
import com.sbro.emucored.BuildConfig
import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.data.DsSettingsPolicy
import java.util.concurrent.atomic.AtomicBoolean

/**
 * Centralized, best-effort product analytics.
 *
 * Event methods intentionally accept only bounded technical values. Never add game titles,
 * serials, file paths, account identifiers, or other user-provided strings here.
 */
object AppAnalytics {
    private const val TAG = "AppAnalytics"

    private val ready = AtomicBoolean(false)

    @Volatile
    private var firebaseAnalytics: FirebaseAnalytics? = null

    fun initialize(context: Context) {
        if (ready.get()) return

        runCatching {
            val analytics = FirebaseAnalytics.getInstance(context.applicationContext)
            analytics.setConsent(
                mapOf(
                    FirebaseAnalytics.ConsentType.ANALYTICS_STORAGE to
                        FirebaseAnalytics.ConsentStatus.GRANTED,
                    FirebaseAnalytics.ConsentType.AD_STORAGE to
                        FirebaseAnalytics.ConsentStatus.DENIED,
                    FirebaseAnalytics.ConsentType.AD_USER_DATA to
                        FirebaseAnalytics.ConsentStatus.DENIED,
                    FirebaseAnalytics.ConsentType.AD_PERSONALIZATION to
                        FirebaseAnalytics.ConsentStatus.DENIED
                )
            )
            analytics.setAnalyticsCollectionEnabled(true)
            analytics.setUserProperty(
                "build_type",
                if (BuildConfig.DEBUG) "debug" else "release"
            )
            firebaseAnalytics = analytics
            ready.set(true)
        }.onFailure { error ->
            Log.w(TAG, "Firebase Analytics initialization failed", error)
        }
    }

    fun logOnboardingCompleted(performanceProfile: Int) {
        logEvent("onboarding_complete") {
            putString("performance_profile", AnalyticsDimensions.performanceProfile(performanceProfile))
        }
    }

    fun logEmulationStarted(
        launchType: String,
        console: ConsolePlatform,
        renderer: Int,
        upscaleMultiplier: Float,
        performanceProfile: Int,
        saveStateLoad: Boolean
    ) {
        logEvent("emulation_start") {
            putString("launch_type", AnalyticsDimensions.sanitizeLaunchType(launchType))
            putString("console", console.name.lowercase())
            // Only these two take the renderer and scale of the app; the others have their own core options.
            if (console == ConsolePlatform.N3DS || console == ConsolePlatform.NDS) {
                putString("renderer", AnalyticsDimensions.renderer(renderer))
                putString("upscale", AnalyticsDimensions.upscale(upscaleMultiplier))
            }
            putString("performance_profile", AnalyticsDimensions.performanceProfile(performanceProfile))
            putLong("save_state_load", saveStateLoad.toAnalyticsLong())
        }
    }

    fun logEmulationStartFailed(launchType: String, reason: String) {
        logEvent("emulation_start_failed") {
            putString("launch_type", AnalyticsDimensions.sanitizeLaunchType(launchType))
            putString("reason", AnalyticsDimensions.sanitizeFailureReason(reason))
        }
    }

    fun logEmulationEnded(activePlayTimeMs: Long, console: ConsolePlatform) {
        val safeDurationMs = activePlayTimeMs.coerceAtLeast(0L)
        logEvent("emulation_end") {
            putLong("duration_seconds", safeDurationMs / 1_000L)
            putString("duration_bucket", AnalyticsDimensions.durationBucket(safeDurationMs))
            putString("console", console.name.lowercase())
        }
    }

    fun logSaveStateAction(action: String, automatic: Boolean, success: Boolean) {
        logEvent("save_state_action") {
            putString("action", AnalyticsDimensions.sanitizeSaveStateAction(action))
            putLong("automatic", automatic.toAnalyticsLong())
            putLong("success", success.toAnalyticsLong())
        }
    }

    fun logProPromoImpression(placement: String) {
        logEvent("pro_promo_impression") {
            putString("placement", AnalyticsDimensions.proPlacement(placement))
        }
    }

    fun logProPromoAction(placement: String, action: String, dismissStreak: Int) {
        logEvent("pro_promo_action") {
            putString("placement", AnalyticsDimensions.proPlacement(placement))
            putString("action", AnalyticsDimensions.proPromoAction(action))
            putLong("dismiss_streak", dismissStreak.toLong().coerceIn(0L, 99L))
        }
    }

    fun logProReminderShown(dismissStreak: Int) {
        logEvent("pro_reminder_shown") {
            putLong("dismiss_streak", dismissStreak.toLong().coerceIn(0L, 99L))
        }
    }

    fun logProReminderAction(action: String, dismissStreak: Int) {
        logEvent("pro_reminder_action") {
            putString("action", AnalyticsDimensions.proReminderAction(action))
            putLong("dismiss_streak", dismissStreak.toLong().coerceIn(0L, 99L))
        }
    }

    private inline fun logEvent(name: String, buildParams: Bundle.() -> Unit) {
        if (!ready.get()) return
        val analytics = firebaseAnalytics ?: return
        runCatching {
            analytics.logEvent(name, Bundle().apply(buildParams))
        }.onFailure { error ->
            Log.w(TAG, "Failed to log analytics event: $name", error)
        }
    }

    private fun Boolean.toAnalyticsLong(): Long = if (this) 1L else 0L
}

internal object AnalyticsDimensions {
    private val launchTypes = setOf("game", "autotest", "smoke_test")
    private val failureReasons = setOf("console_not_recognized", "image_unreadable", "core_start_failed")
    private val saveStateActions = setOf("save", "load")
    private val proPlacements = setOf("library", "themes", "controls", "profile")
    private val proPromoActions = setOf("get_pro", "learn_more", "dismiss")
    private val proReminderActions = setOf("get_pro", "later")

    fun proPlacement(value: String): String = value.takeIf(proPlacements::contains) ?: "unknown"

    fun proPromoAction(value: String): String = value.takeIf(proPromoActions::contains) ?: "unknown"

    fun proReminderAction(value: String): String = value.takeIf(proReminderActions::contains) ?: "unknown"

    fun sanitizeLaunchType(value: String): String = value.takeIf(launchTypes::contains) ?: "unknown"

    fun sanitizeFailureReason(value: String): String = value.takeIf(failureReasons::contains) ?: "unknown"

    fun sanitizeSaveStateAction(value: String): String = value.takeIf(saveStateActions::contains) ?: "unknown"

    fun renderer(value: Int): String = when (value) {
        RendererDefaults.OPENGL -> "opengl"
        RendererDefaults.VULKAN -> "vulkan"
        DsSettingsPolicy.RENDERER_SOFTWARE -> "software"
        else -> "unknown"
    }

    fun performanceProfile(value: Int): String = when (PerformanceProfiles.normalize(value)) {
        PerformanceProfiles.FAST -> "fast"
        else -> "safe"
    }

    fun upscale(value: Float): String = when {
        !value.isFinite() || value <= 1f -> "native"
        value < 2.5f -> "2x"
        value < 3.5f -> "3x"
        else -> "4x_plus"
    }

    fun durationBucket(activePlayTimeMs: Long): String = when {
        activePlayTimeMs < 60_000L -> "under_1m"
        activePlayTimeMs < 5 * 60_000L -> "1_5m"
        activePlayTimeMs < 15 * 60_000L -> "5_15m"
        activePlayTimeMs < 30 * 60_000L -> "15_30m"
        activePlayTimeMs < 60 * 60_000L -> "30_60m"
        else -> "over_60m"
    }
}
