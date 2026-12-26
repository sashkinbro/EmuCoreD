// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: LicenseRef-EmuCoreD-Proprietary
package com.sbro.emucored.core.ds

import java.io.File
import java.util.Locale
import java.util.zip.CRC32

/**
 * Names the save and the states of a game opened through the system file picker. The name comes from
 * the game itself, so another folder, a moved file or another phone still finds them. It used to be
 * a hash of the file's address; saves with such a name are taken over on the first launch.
 */
internal object DsSaveName {
    const val HEADER_SIZE = 0x200
    private const val NO_TITLE = "DS"
    private val KEY = Regex("-([A-Z0-9_]{4})-([0-9a-f]{8})$")
    private val SLOT = Regex("(slot\\d+)\\..+")

    /** The readable part of a save's name, for lists. */
    fun title(name: String): String = name.replace(KEY, "")

    /**
     * The name to use for the game with this [header]; [legacy] is the name it had before.
     * Nothing is ever overwritten: if both names have a save, the old one stays in use.
     */
    fun resolve(saves: File, states: File, header: ByteArray, displayName: String, legacy: String): String {
        if (header.size < HEADER_SIZE) return legacy
        val code = String(header, 0x0C, 4, Charsets.ISO_8859_1).uppercase(Locale.ROOT)
            .map { if (it in 'A'..'Z' || it in '0'..'9') it else '_' }.joinToString("")
        val crc = CRC32().apply { update(header, 0, HEADER_SIZE) }.value
        val title = displayName.substringBeforeLast('.').replace(Regex("[^A-Za-z0-9._-]+"), "_").trim('_', '.').take(90)
            .ifBlank { NO_TITLE }
        val name = existing(saves, states, title, code, "%08x".format(Locale.ROOT, crc))
            ?: "$title-$code-${"%08x".format(Locale.ROOT, crc)}"
        return if (takeOver(saves, states, legacy, name)) name else legacy
    }

    /** The same game under any file name, or a new version of it put in place of the old one. */
    private fun existing(saves: File, states: File, title: String, code: String, crc: String): String? {
        val names = saves.listFiles().orEmpty().filter { it.isFile && it.extension == "sav" }
            .sortedByDescending(File::lastModified).map(File::nameWithoutExtension) +
            states.listFiles().orEmpty().filter(File::isDirectory).sortedByDescending(File::lastModified).map(File::getName)
        return names.firstOrNull { it.endsWith("-$code-$crc") }
            ?: names.takeIf { title != NO_TITLE }?.firstOrNull { name ->
                KEY.find(name)?.let { it.groupValues[1] == code && name.substring(0, it.range.first) == title } == true
            }
    }

    private fun takeOver(saves: File, states: File, legacy: String, name: String): Boolean {
        val oldSave = File(saves, "$legacy.sav")
        val newSave = File(saves, "$name.sav")
        if (oldSave.isFile) {
            if (newSave.exists() || !oldSave.renameTo(newSave)) return false
        }
        val oldStates = File(states, legacy)
        val files = oldStates.listFiles().orEmpty()
        if (files.isNotEmpty()) {
            val newStates = File(states, name).apply { mkdirs() }
            // A slot is its state with the picture and the description next to it.
            files.groupBy { SLOT.matchEntire(it.name)?.groupValues?.get(1) ?: it.name }.values.forEach { slot ->
                if (slot.none { File(newStates, it.name).exists() }) slot.forEach { it.renameTo(File(newStates, it.name)) }
            }
        }
        oldStates.delete() // Only goes if nothing is left in it.
        return true
    }
}
