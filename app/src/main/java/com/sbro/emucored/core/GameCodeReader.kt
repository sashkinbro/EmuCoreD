// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core

import android.content.Context
import androidx.core.net.toUri
import com.sbro.emucored.data.GameLibraryCacheRepository
import com.sbro.emucored.data.GamePlatform
import java.io.File
import java.io.InputStream
import java.util.zip.ZipInputStream

/**
 * The code printed on the box or the cartridge, only to be shown: play time, statistics and walkthroughs keep the
 * serial they have always been stored under. Null for games that carry none, such as every NES game.
 */
internal object GameCodeReader {
    // A Super Nintendo header with a copier header before it ends here.
    private const val CARTRIDGE_BYTES = 0x10200
    /** The header of a Virtual Boy game is at the end of the cartridge. */
    private const val VB_HEADER_BYTES = 0x220

    fun read(context: Context, path: String, platform: GamePlatform, libraryPaths: List<String>): String? = runCatching {
        when (platform) {
            GamePlatform.GAMECUBE, GamePlatform.WII -> DiscHeaderReader.read(context, path)?.gameId
            // The core reads it for the library; it is busy with the game now.
            GamePlatform.WIIU, GamePlatform.N3DS, GamePlatform.NDS -> fromLibrary(context, path, platform, libraryPaths)
            GamePlatform.NES -> null
            GamePlatform.VB -> cartridge(platform, open(context, path)?.use { it.readLast(VB_HEADER_BYTES) } ?: return null)
            else -> cartridge(platform, open(context, path)?.use { it.readUpTo(CARTRIDGE_BYTES) } ?: return null)
        }
    }.getOrNull()

    private fun fromLibrary(context: Context, path: String, platform: GamePlatform, libraryPaths: List<String>): String? {
        val games = GameLibraryCacheRepository(context).loadSnapshot(GameLibraryCacheRepository.libraryKey(libraryPaths)).games
            .filter { it.platform == platform && !it.serial.isNullOrBlank() }
        // Another launcher names the same file differently.
        val name = DocumentPathResolver.getDisplayName(context, path)
        return (games.find { it.path == path } ?: games.singleOrNull { it.fileName.equals(name, true) })?.serial
    }

    internal fun cartridge(platform: GamePlatform, rom: ByteArray): String? = when (platform) {
        GamePlatform.GBA -> if (rom.at(0xB2) == 0x96) rom.code(0xAC)?.let { "AGB-$it" } else null
        // Only late Game Boy Color games have one, in the last four letters of the title.
        GamePlatform.GB, GamePlatform.GBC -> if (rom.at(0x143) and 0x80 != 0 && rom.at(0x14B) == 0x33)
            rom.code(0x13F)?.takeIf { it[0] in "ABHKV" }?.let { "CGB-$it" } else null
        GamePlatform.N64 -> n64(rom)?.let { "NUS-$it" }
        GamePlatform.SNES -> snes(rom)?.let { "SNS-$it" }
        GamePlatform.VB -> rom.code(rom.size - 0x205)?.takeIf { it[0] == 'V' }?.let { "VUE-$it" }
        else -> null
    }

    /** Dumps come in three byte orders. */
    private fun n64(rom: ByteArray): String? {
        val order = when (rom.at(0)) { 0x80 -> 0; 0x37 -> 1; 0x40 -> 3; else -> return null }
        if (rom.size < 0x40) return null
        return ByteArray(4) { rom[(0x3B + it) xor order] }.code(0)
    }

    private fun snes(rom: ByteArray): String? {
        val copier = if (rom.at(0) != -1 && rom.size > 0x8200) listOf(0, 0x200) else listOf(0)
        for (start in copier) for (header in listOf(0x7FB0, 0xFFB0)) {
            val at = start + header
            // The checksum and its complement tell a header from code.
            val complement = rom.at(at + 0x2C) or (rom.at(at + 0x2D) shl 8)
            val sum = rom.at(at + 0x2E) or (rom.at(at + 0x2F) shl 8)
            if (rom.at(at + 0x2F) >= 0 && complement xor sum == 0xFFFF)
                return if (rom.at(at + 0x2A) == 0x33) rom.code(at + 2) ?: rom.shortCode(at + 2) else null
        }
        return null
    }

    private fun ByteArray.at(index: Int): Int = if (index in indices) this[index].toInt() and 0xFF else -1

    private fun ByteArray.code(index: Int): String? {
        if (index < 0 || index + 4 > size) return null
        return String(this, index, 4, Charsets.ISO_8859_1).takeIf { code -> code.all { it in 'A'..'Z' || it in '0'..'9' } }
    }

    /** The first Super Nintendo games have two letters and two spaces. */
    private fun ByteArray.shortCode(index: Int): String? =
        if (at(index + 2) == 0x20 && at(index + 3) == 0x20) String(this, index, 2, Charsets.ISO_8859_1)
            .takeIf { code -> code.all { it in 'A'..'Z' || it in '0'..'9' } } else null

    private fun InputStream.readUpTo(length: Int): ByteArray {
        val bytes = ByteArray(length)
        var filled = 0
        while (filled < length) {
            val count = read(bytes, filled, length - filled)
            if (count <= 0) break
            filled += count
        }
        return bytes.copyOf(filled)
    }

    internal fun InputStream.readLast(length: Int): ByteArray {
        var last = ByteArray(0)
        val buffer = ByteArray(0x10000)
        while (true) {
            val count = read(buffer)
            if (count < 0) return last
            last = (last + buffer.copyOf(count)).let { it.copyOfRange(maxOf(0, it.size - length), it.size) }
        }
    }

    private fun open(context: Context, path: String): InputStream? {
        val archived = ArchiveGameIdentity.parse(path)
        if (archived == null) {
            val stream = file(context, path) ?: return null
            return if (path.endsWith(".zip", true)) ZipInputStream(stream).also { it.nextEntry } else stream
        }
        val zip = ZipInputStream(file(context, archived.archive) ?: return null)
        while (true) {
            val entry = zip.nextEntry ?: break
            if (entry.name == archived.entry) return zip
        }
        zip.close()
        return null
    }

    private fun file(context: Context, path: String): InputStream? = when {
        path.startsWith("content://") -> context.contentResolver.openInputStream(path.toUri())
        path.startsWith("file://") -> File(requireNotNull(path.toUri().path)).inputStream()
        else -> File(path.removePrefix("!")).inputStream()
    }
}
