// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core

import android.content.Context
import android.content.SharedPreferences
import java.util.concurrent.ConcurrentHashMap

/**
 * Persistent store for ECD core config values.
 *
 * The core reads its `config.ini` from the user directory; EmuCoreD writes the
 * values it owns into this store and mirrors them into the ini on every
 * session start, then asks the core to reload its settings.
 */
object CoreOptionStore {
    private const val PREFS_NAME = "emucore_core_config"
    private var prefs: SharedPreferences? = null
    // Written by the settings and the serial core thread, read from the UI and the input path.
    private val cache = ConcurrentHashMap<String, String>()

    fun value(key: String): String? = cache[key]

    fun optional(key: String): String? = cache[key]

    /** All persisted core config values. */
    fun persistedEntries(): Map<String, String> = HashMap(cache)

    fun boolean(key: String, fallback: Boolean): Boolean =
        cache[key]?.toBooleanStrictOrNull() ?: fallback

    fun int(key: String, fallback: Int): Int = cache[key]?.toIntOrNull() ?: fallback

    fun set(key: String, value: String) {
        val current = N3dsCoreOptions.currentValue(key, value)
        cache[key] = current
        prefs?.edit()?.putString(key, current)?.apply()
    }

    fun remove(key: String) {
        cache.remove(key)
        prefs?.edit()?.remove(key)?.apply()
    }

    fun initialize(context: Context) {
        prefs = context.applicationContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
        cache.clear()
        prefs?.all?.forEach { (key, value) -> (value as? String)?.let { cache[key] = N3dsCoreOptions.currentValue(key, it) } }
    }
}
