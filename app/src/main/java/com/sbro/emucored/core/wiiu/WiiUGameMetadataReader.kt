// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import android.content.Context
import android.graphics.Bitmap
import com.sbro.emucored.data.CoverStorage
import java.io.File
import java.security.MessageDigest

/**
 * The name, title number and icon a Wii U game carries. The core reads them, so the first [read] of a library scan
 * starts its process; [close] lets it go when the scan is over.
 */
object WiiUGameMetadataReader {
    class Metadata(val title: String?, val serial: String?)

    private var prober: WiiUProber? = null

    @Synchronized fun read(context: Context, path: String): Metadata? {
        val current = prober ?: WiiUProber(context, WiiUUserFiles.directory(context).absolutePath).also { prober = it }
        // An encrypted image without its key has neither a name nor a number: the file name has to do.
        val info = runCatching { current.probe(path, icon = true) }.getOrNull() ?: return null
        info.icon?.let { saveIcon(context, path, it, info.iconWidth, info.iconHeight) }
        return Metadata(info.name?.replace(Regex("\\s*\\n\\s*"), " "), info.titleId?.uppercase())
    }

    @Synchronized fun close() {
        prober?.close()
        prober = null
    }

    /** Updates and add-ons are stored like games but cannot be started; they belong into the console's storage. */
    fun isAddOn(serial: String?): Boolean =
        serial != null && serial.length == 16 && serial.substring(0, 8).uppercase() in setOf("0005000E", "0005000C")

    /** The game's own icon, kept by the last [read]: stands in when there is no cover. */
    fun icon(context: Context, path: String): String? = iconFile(context, path).takeIf { it.length() > 0L }?.absolutePath

    private fun iconFile(context: Context, path: String): File {
        val name = MessageDigest.getInstance("SHA-256").digest(path.toByteArray()).joinToString("") { "%02x".format(it) }
        return File(CoverStorage.coverRoot(context), "embedded-wiiu/$name.png")
    }

    private fun saveIcon(context: Context, path: String, pixels: IntArray, width: Int, height: Int) {
        val _ = runCatching {
            val target = iconFile(context, path)
            target.parentFile?.mkdirs()
            val temporary = File.createTempFile("icon", ".tmp", target.parentFile)
            val bitmap = Bitmap.createBitmap(pixels, width, height, Bitmap.Config.ARGB_8888)
            temporary.outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
            if (!temporary.renameTo(target)) temporary.delete()
        }
    }
}
