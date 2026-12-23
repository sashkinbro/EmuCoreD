// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import android.content.Context
import android.os.Bundle
import android.os.RemoteException

/** What a file says about itself. [error] is null when it can be started. */
class WiiUTitleInfo(
    val error: String?,
    /** 16 hex digits, or null for a homebrew program without one. */
    val titleId: String?,
    val name: String?,
    /** JPN, USA, EUR, CHN, KOR, TWN, or null when it covers several. */
    val region: String?,
    /** wua, folder, disc, nus, wuhb or rpx. */
    val format: String?,
    val version: Int,
    val iconWidth: Int = 0,
    val iconHeight: Int = 0,
    /** ARGB. */
    val icon: IntArray? = null
) {
    companion object {
        internal fun toBundle(values: Array<String>?, icon: IntArray?) = Bundle().apply {
            putStringArray("values", values)
            putIntArray("icon", icon)
        }
        internal fun fromBundle(bundle: Bundle): WiiUTitleInfo? = of(bundle.getStringArray("values"), bundle.getIntArray("icon"))
        internal fun of(values: Array<String>?, icon: IntArray?): WiiUTitleInfo? {
            if (values == null || values.size != 6) return null
            fun text(index: Int) = values[index].trim().ifEmpty { null }
            val hasIcon = icon != null && icon.size > 2 && icon.size - 2 == icon[0] * icon[1]
            return WiiUTitleInfo(text(0), text(1), text(2), text(3), text(4), values[5].toIntOrNull() ?: 0,
                if (hasIcon) icon[0] else 0, if (hasIcon) icon[1] else 0, if (hasIcon) icon.copyOfRange(2, icon.size) else null)
        }
    }
}

/** Looks into game files without starting them. Keep one open for a whole library scan. Blocks; not for the main thread. */
class WiiUProber(context: Context, private val userDirectory: String) : AutoCloseable {
    private val host = WiiUAndroidHost(context)
    private var link: WiiULink? = null

    /** Null when the core is not available; a file that brings the core down also answers null. */
    @Synchronized fun probe(path: String, icon: Boolean = false): WiiUTitleInfo? {
        val current = link ?: host.connect(userDirectory, forGame = false) {}?.also { link = it } ?: return null
        return try {
            WiiUTitleInfo.fromBundle(current.service.probe(path, icon))
        } catch (_: RemoteException) {
            close()
            null
        }
    }

    @Synchronized override fun close() {
        link?.close()
        link = null
    }
}
