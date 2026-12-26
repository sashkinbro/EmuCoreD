// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core

import android.content.Context
import androidx.core.net.toUri
import java.io.File
import java.io.InputStream
import java.nio.charset.Charset
import java.util.zip.Inflater

/** The identifying part of a GameCube/Wii disc header: the six-character game ID and the internal name. */
internal data class DiscHeader(val gameId: String, val discNumber: Int, val internalName: String)

/**
 * Reads the 0x60 byte disc header straight from the container, so the library can tell which game a
 * file is even when it was renamed or shortened ("MGS - The Twin Snakes"). Covers plain ISO/GCM,
 * RVZ/WIA, GCZ, CISO and WBFS; anything else simply yields no header and the file name is used.
 */
internal object DiscHeaderReader {
    private const val HEADER_SIZE = 0x60
    private const val GAMECUBE_MAGIC_OFFSET = 0x1C
    private const val WII_MAGIC_OFFSET = 0x18
    private const val GAMECUBE_MAGIC = 0xC2339F3DL
    private const val WII_MAGIC = 0x5D1C9EA3L

    /** Random access to the first bytes of an image. */
    fun interface Source {
        fun read(offset: Long, length: Int): ByteArray?
    }

    fun read(context: Context, path: String): DiscHeader? = runCatching {
        parse(streamSource { open(context, path) })
    }.getOrNull()

    internal fun parse(source: Source): DiscHeader? {
        val start = source.read(0, 0x40) ?: return null
        val offset: Long = when {
            start.startsWith("RVZ\u0001") || start.startsWith("WIA\u0001") -> 0x58L
            start.startsWith("CISO") -> 0x8000L
            start.startsWith("WBFS") -> 1L shl (start[8].toInt() and 0xFF).coerceIn(9, 12)
            start.size >= 4 && start[0] == 0xC0.toByte() && start[1] == 0x01.toByte() &&
                start[2] == 0x0B.toByte() && start[3] == 0xB1.toByte() -> return gcz(source)
            else -> 0L
        }
        return header(source.read(offset, HEADER_SIZE))
    }

    private fun gcz(source: Source): DiscHeader? {
        val head = source.read(0, 0x30) ?: return null
        val compressed = le64(head, 8)
        val blocks = le32(head, 0x18)
        if (blocks <= 0) return null
        val pointers = source.read(0x20, 16) ?: return null
        val first = le64(pointers, 0)
        val uncompressed = first and (1L shl 63) != 0L
        val begin = first and (1L shl 63).inv()
        val end = if (blocks > 1) le64(pointers, 8) and (1L shl 63).inv() else compressed
        val size = (end - begin).toInt()
        if (size <= 0 || size > 0x40000) return null
        val data = source.read(0x20L + 12L * blocks + begin, size) ?: return null
        if (uncompressed) return header(data.copyOf(HEADER_SIZE.coerceAtMost(data.size)))
        val inflater = Inflater()
        return try {
            inflater.setInput(data)
            val out = ByteArray(HEADER_SIZE)
            var filled = 0
            while (filled < HEADER_SIZE && !inflater.finished()) {
                val n = inflater.inflate(out, filled, HEADER_SIZE - filled)
                if (n == 0 && (inflater.needsInput() || inflater.needsDictionary())) break
                filled += n
            }
            if (filled == HEADER_SIZE) header(out) else null
        } finally {
            inflater.end()
        }
    }

    internal fun header(bytes: ByteArray?): DiscHeader? {
        if (bytes == null || bytes.size < HEADER_SIZE) return null
        val gameCube = be32(bytes, GAMECUBE_MAGIC_OFFSET) == GAMECUBE_MAGIC
        val wii = be32(bytes, WII_MAGIC_OFFSET) == WII_MAGIC
        if (!gameCube && !wii) return null
        val id = String(bytes, 0, 6, Charsets.ISO_8859_1)
        if (!id.all { it in '0'..'9' || it in 'A'..'Z' }) return null
        val nameBytes = bytes.copyOfRange(0x20, 0x60)
        val length = nameBytes.indexOf(0).let { if (it < 0) nameBytes.size else it }
        // Japanese discs store the name as Shift-JIS, every other region as Latin-1.
        val charset = if (id[3] == 'J') SHIFT_JIS else Charsets.ISO_8859_1
        val name = String(nameBytes, 0, length, charset).replace(Regex("\\s+"), " ").trim()
        return DiscHeader(id, bytes[6].toInt() and 0xFF, name)
    }

    private val SHIFT_JIS: Charset = runCatching { Charset.forName("Shift_JIS") }.getOrDefault(Charsets.ISO_8859_1)

    private fun ByteArray.startsWith(text: String): Boolean =
        size >= text.length && text.indices.all { this[it].toInt().toChar() == text[it] }

    private fun be32(b: ByteArray, o: Int): Long =
        ((b[o].toLong() and 0xFF) shl 24) or ((b[o + 1].toLong() and 0xFF) shl 16) or
            ((b[o + 2].toLong() and 0xFF) shl 8) or (b[o + 3].toLong() and 0xFF)

    private fun le32(b: ByteArray, o: Int): Int =
        (b[o].toInt() and 0xFF) or ((b[o + 1].toInt() and 0xFF) shl 8) or
            ((b[o + 2].toInt() and 0xFF) shl 16) or ((b[o + 3].toInt() and 0xFF) shl 24)

    private fun le64(b: ByteArray, o: Int): Long =
        (le32(b, o).toLong() and 0xFFFFFFFFL) or (le32(b, o + 4).toLong() shl 32)

    private inline fun streamSource(crossinline open: () -> InputStream?) = Source { offset, length ->
        open()?.use { stream ->
            var skipped = 0L
            while (skipped < offset) {
                val n = stream.skip(offset - skipped)
                if (n <= 0) {
                    if (stream.read() < 0) return@use null
                    skipped++
                } else skipped += n
            }
            val buffer = ByteArray(length)
            var filled = 0
            while (filled < length) {
                val n = stream.read(buffer, filled, length - filled)
                if (n <= 0) break
                filled += n
            }
            if (filled == length) buffer else null
        }
    }

    private fun open(context: Context, path: String): InputStream? = when {
        path.startsWith("content://") -> context.contentResolver.openInputStream(path.toUri())
        path.startsWith("file://") -> File(requireNotNull(path.toUri().path)).inputStream()
        else -> File(path.removePrefix("!")).inputStream()
    }
}
