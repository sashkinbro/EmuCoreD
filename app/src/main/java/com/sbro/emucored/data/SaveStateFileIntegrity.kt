// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.data

import java.io.File
import java.io.InputStream
import java.io.RandomAccessFile
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.security.MessageDigest

/** Offline framing/integrity checks; the engine still verifies its ROM and internal state on load. */
object SaveStateFileIntegrity {
    const val MAX_STATE_BYTES = 1_073_741_824L
    fun sha256(file: File): String {
        val digest = MessageDigest.getInstance("SHA-256")
        file.inputStream().buffered().use { input ->
            val buffer = ByteArray(128 * 1024)
            while (true) {
                val read = input.read(buffer)
                if (read < 0) break
                digest.update(buffer, 0, read)
            }
        }
        return digest.digest().joinToString("") { "%02x".format(it.toInt() and 255) }
    }

    fun n3dsTitleId(file: File): String? = runCatching {
        file.inputStream().use { input ->
            val bytes = ByteArray(12)
            require(input.read(bytes) == bytes.size && bytes.copyOfRange(0, 4).contentEquals(byteArrayOf(67, 83, 84, 27)))
            "%016X".format(ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN).getLong(4))
        }
    }.getOrNull()

    fun validate(file: File, platform: GamePlatform): Boolean = runCatching {
        require(file.isFile && file.length() in 17..MAX_STATE_BYTES)
        file.inputStream().buffered().use { input ->
            val header = ByteArray(minOf(file.length(), 256).toInt())
            var offset = 0
            while (offset < header.size) {
                val read = input.read(header, offset, header.size - offset)
                require(read > 0)
                offset += read
            }
            val bytes = ByteBuffer.wrap(header).order(ByteOrder.LITTLE_ENDIAN)
            when (platform) {
                GamePlatform.N3DS -> {
                    require(header.size == 256 && header.copyOfRange(0, 4).contentEquals(byteArrayOf(67, 83, 84, 27)))
                    require(file.length() > 260)
                    // Standard Zstandard frame magic, after ECD's fixed CST header.
                    require(ByteArray(4) { input.read().also { require(it >= 0) }.toByte() }
                        .contentEquals(byteArrayOf(0x28, 0xB5.toByte(), 0x2F, 0xFD.toByte())))
                }
                GamePlatform.NDS -> {
                    require(header.copyOfRange(0, 4).contentEquals("MELN".toByteArray()))
                    require(bytes.getShort(4).toInt() == 13)
                    require((bytes.getInt(8).toLong() and 0xFFFFFFFFL) == file.length())
                }
                GamePlatform.GAMECUBE, GamePlatform.WII -> {
                    require(header.size >= 48 && header.take(6).all { it.toInt() in 32..126 })
                    require(bytes.getInt(8) == 0)
                    require((bytes.getInt(24).toLong() and 0xFFFFFFFFL) == 0xBAADBABEL + 192)
                    val versionLength = bytes.getInt(28)
                    require(versionLength in 1..1024 && file.length() > 48L + versionLength)
                    // Extended header follows a variable-length build string.
                    file.inputStream().use { extended ->
                        var remaining = 32L + versionLength
                        while (remaining > 0) { val skipped = extended.skip(remaining); require(skipped > 0); remaining -= skipped }
                        val fields = ByteArray(16)
                        var read = 0
                        while (read < fields.size) { val n = extended.read(fields, read, fields.size - read); require(n > 0); read += n }
                        val e = ByteBuffer.wrap(fields).order(ByteOrder.LITTLE_ENDIAN)
                        require(e.short.toInt() == 1 && e.short.toInt() in 0..1)
                        require(e.int == 0 && e.long in 1..MAX_STATE_BYTES)
                    }
                }
                // Packed pieces with their lengths, a zero at the end; each carries a checksum, see core/wiiu/bridge/StateFile.cpp.
                GamePlatform.WIIU -> {
                    require(header.copyOfRange(0, 8).contentEquals("ECDWIIU1".toByteArray()))
                    RandomAccessFile(file, "r").use { pieces ->
                        var at = 8L
                        while (true) {
                            pieces.seek(at)
                            val size = Integer.reverseBytes(pieces.readInt())
                            at += 4
                            if (size == 0) break
                            require(size > 0 && at + size < file.length())
                            at += size
                        }
                        require(at == file.length())
                    }
                }
                else -> {
                    require(header.size >= 32)
                    val magic = bytes.long
                    require(magic == FIRST_CONSOLE_STATE || magic == CONSOLE_STATE)
                    bytes.long // Native ROM identity. Native load compares it to the actual loaded ROM.
                    val expectedChecksum = bytes.long
                    val size = bytes.long
                    require(size in 1..67_108_864L && file.length() == size + 32)
                    val checksum = file.inputStream().use { payload ->
                        require(payload.skip(32) == 32L)
                        if (magic == CONSOLE_STATE) hashState(payload) else hashBytes(payload)
                    }
                    require(checksum == expectedChecksum)
                }
            }
        }
        true
    }.getOrDefault(false)

    // "ECSTATE1" and "ECSTATE2" in the first eight bytes; the bridges write the second.
    private const val FIRST_CONSOLE_STATE = 0x3145544154534345L
    private const val CONSOLE_STATE = 0x3245544154534345L
    private const val HASH_START = 1469598103934665603L
    private const val HASH_PRIME = 1099511628211L

    private fun hashBytes(payload: InputStream): Long {
        var hash = HASH_START
        val buffer = ByteArray(128 * 1024)
        while (true) {
            val n = payload.read(buffer)
            if (n < 0) return hash
            for (i in 0 until n) hash = (hash xor (buffer[i].toLong() and 255)) * HASH_PRIME
        }
    }

    /** The same as hashState in core/common/android_output.h. */
    internal fun hashState(payload: InputStream): Long {
        val lanes = LongArray(4) { HASH_START + it }
        val buffer = ByteArray(128 * 1024)
        val words = ByteBuffer.wrap(buffer).order(ByteOrder.LITTLE_ENDIAN)
        while (true) {
            var filled = 0
            while (filled < buffer.size) {
                val n = payload.read(buffer, filled, buffer.size - filled)
                if (n < 0) break
                filled += n
            }
            val whole = filled - filled % 32
            for (at in 0 until whole step 8) {
                val lane = at / 8 % 4
                lanes[lane] = (lanes[lane] xor words.getLong(at)).rotateLeft(29) * HASH_PRIME
            }
            if (filled == buffer.size) continue
            var hash = HASH_START
            for (lane in lanes) hash = (hash xor lane xor (lane ushr 32)) * HASH_PRIME
            for (at in whole until filled) hash = (hash xor (buffer[at].toLong() and 255)) * HASH_PRIME
            return hash
        }
    }
}
