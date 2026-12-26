// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.keys

import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.security.MessageDigest
import java.util.Locale

private fun String.hexBytes(): ByteArray = chunked(2).map { it.toInt(16).toByte() }.toByteArray()
private fun ByteArray.hex(): String = joinToString("") { "%02x".format(Locale.ROOT, it) }
private fun ByteArray.sha256(): String = MessageDigest.getInstance("SHA-256").digest(this).hex()

/** Only hashes of the console's keys are here: enough to tell a right key from a wrong one, and to open nothing. */
internal object N3dsKeys {
    private val GAME_KEYS = mapOf(
        "slot0x2CKeyX" to "585b02cd02ab39afd91ebe4a2189070e50c93df5ba5461eb91782910ecacb282",
        "slot0x25KeyX" to "7e878dde92938e4c717dd53d1ea35a75633f5130d8cfd7c76c8f4a8fb87050cd",
        "slot0x18KeyX" to "76c76b655db85219c5d35d517ffaf7a43ebad66e31fbdd5743925937a893ccfc",
        "slot0x1BKeyX" to "9a201e7c3737f3722e5b578d11837f197ca65bf52625b2690693e4165352c6bb"
    )
    /** Opens the ticket of a CIA package, together with common0. */
    private const val TICKET_KEY = "slot0x3DKeyX"
    private const val TICKET_KEY_HASH = "15e3178573309efea839bad5edf875cca121d2130a32d74352bc3cba49e290b8"
    private const val FIRST_KEY = "slot0x2CKeyX"
    private const val BOOT_ROM_BYTES = 65536
    private const val BOOT_ROM_FIRST_KEY = 55760
    private const val SEED_HEADER = 16
    private const val SEED_ENTRY = 32
    private const val MAX_SEEDS = 100_000

    private val LINE = Regex("([A-Za-z0-9]{1,40})\\s*=\\s*([0-9A-Fa-f]{2,2048})")
    private val SLOT = Regex("slot0x([0-9A-F]{1,2})Key([XYN])", RegexOption.IGNORE_CASE)
    private val COMMON = Regex("common([0-5])", RegexOption.IGNORE_CASE)

    /** The keys of a file with sections (keys.txt) or without them (aes_keys.txt), as "SECTION:name" to hex. */
    fun parse(text: String): Map<String, String> {
        val keys = LinkedHashMap<String, String>()
        var section = "AES"
        for (raw in text.lineSequence()) {
            val line = raw.trim().removePrefix("\uFEFF")
            if (line.startsWith(":")) { section = line.drop(1).trim().uppercase(Locale.ROOT); continue }
            val (name, value) = LINE.matchEntire(line.substringBefore('#').trim())?.destructured ?: continue
            if (value.length % 2 != 0) continue
            val canonical = if (section != "AES") name else SLOT.matchEntire(name)?.destructured?.let { (slot, kind) ->
                "slot0x${slot.uppercase(Locale.ROOT).padStart(2, '0')}Key${kind.uppercase(Locale.ROOT)}"
            } ?: COMMON.matchEntire(name)?.let { "common${it.groupValues[1]}" } ?: name
            if (section == "AES" && (canonical.startsWith("slot0x") || canonical.startsWith("common")) && value.length != 32) continue
            keys["$section:$canonical"] = value.lowercase(Locale.ROOT)
        }
        return keys
    }

    fun format(keys: Map<String, String>): String = buildString {
        for ((section, entries) in keys.entries.groupBy { it.key.substringBefore(':') }) {
            append(':').append(section).append('\n')
            entries.forEach { append(it.key.substringAfter(':')).append('=').append(it.value).append('\n') }
        }
    }

    private fun has(keys: Map<String, String>, name: String, hash: String): Boolean =
        keys["AES:$name"]?.hexBytes()?.sha256() == hash

    /** False for a file of another console, and for one that would replace right keys with wrong ones. */
    fun areGenuine(keys: Map<String, String>): Boolean {
        val known = (GAME_KEYS + (TICKET_KEY to TICKET_KEY_HASH)).filterKeys { "AES:$it" in keys }
        return known.isNotEmpty() && known.all { (name, hash) -> has(keys, name, hash) }
    }

    fun state(keys: Map<String, String>, bootRom: Boolean): ConsoleKeyFiles.State {
        val present = GAME_KEYS.filter { (name, hash) -> has(keys, name, hash) || (bootRom && name == FIRST_KEY) }.keys
        val packages = "AES:common0" in keys && (bootRom || has(keys, TICKET_KEY, TICKET_KEY_HASH))
        return when {
            FIRST_KEY !in present -> ConsoleKeyFiles.State.NONE
            present.size == GAME_KEYS.size && packages -> ConsoleKeyFiles.State.COMPLETE
            else -> ConsoleKeyFiles.State.PARTIAL
        }
    }

    fun isBootRom(bytes: ByteArray): Boolean = bytes.size == BOOT_ROM_BYTES &&
        bytes.copyOfRange(BOOT_ROM_FIRST_KEY, BOOT_ROM_FIRST_KEY + 16).sha256() == GAME_KEYS.getValue(FIRST_KEY)

    /** seeddb.bin: title to its whole entry, or null when it is another file. */
    fun seedsIn(bytes: ByteArray): Map<Long, List<Byte>>? {
        if (bytes.size < SEED_HEADER + SEED_ENTRY) return null
        val buffer = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        val count = buffer.getInt(0)
        if (count !in 1..MAX_SEEDS || bytes.size < SEED_HEADER + count * SEED_ENTRY) return null
        if ((4 until SEED_HEADER).any { bytes[it].toInt() != 0 }) return null
        val seeds = LinkedHashMap<Long, List<Byte>>()
        for (index in 0 until count) {
            val offset = SEED_HEADER + index * SEED_ENTRY
            val title = buffer.getLong(offset)
            if (title ushr 48 != 0x0004L) return null
            seeds[title] = bytes.copyOfRange(offset, offset + SEED_ENTRY).asList()
        }
        return seeds
    }

    fun formatSeeds(seeds: Map<Long, List<Byte>>): ByteArray {
        val buffer = ByteBuffer.allocate(SEED_HEADER + seeds.size * SEED_ENTRY).order(ByteOrder.LITTLE_ENDIAN)
        buffer.putInt(seeds.size)
        buffer.position(SEED_HEADER)
        seeds.values.forEach { buffer.put(it.toByteArray()) }
        return buffer.array()
    }
}

/** The same rule for the Wii: its keys are known here by their hashes only. */
internal object WiiKeys {
    private val HASHES = mapOf(
        "de38aeab4fe0c36d828a47e6fd315100e7ce234d3b00aa25e6ad6f5ff2824af8" to "common",
        "b9f42ca27a1e178f0f14ebf1a05d486fa8db8d08875336c4e6e8dfae29f2901c" to "korean",
        "02c596910cebf5af0a03fe6ab0b36c5ba2a4f2ff49abbf387998c5d31e350666" to "sd"
    )
    private const val DUMP_BYTES = 1024
    private const val DUMP_COMMON_KEY = 0x114
    private const val DUMP_KOREAN_KEY = 0x274
    private const val OTP_BYTES = 128
    /** At the same place in the memory of a Wii and of a Wii U. */
    private const val OTP_COMMON_KEY = 0x14
    private val KEY = Regex("(?<![0-9A-Fa-f])[0-9A-Fa-f]{32}(?![0-9A-Fa-f])")

    fun nameOf(key: ByteArray): String? = HASHES[key.sha256()]
    fun isOne(hex: String): Boolean = nameOf(hex.hexBytes()) != null

    /** keys.bin of BootMii, which also holds what makes the console itself. */
    fun isConsoleDump(bytes: ByteArray): Boolean = bytes.size == DUMP_BYTES &&
        nameOf(bytes.copyOfRange(DUMP_COMMON_KEY, DUMP_COMMON_KEY + 16)) == "common"

    /** Name to hex. Takes keys.bin, otp.bin of a Wii or Wii U, or any text that has the keys. */
    fun inFile(bytes: ByteArray): Map<String, String> {
        val candidates = when {
            bytes.size == DUMP_BYTES || bytes.size == OTP_BYTES ->
                listOf(OTP_COMMON_KEY, DUMP_COMMON_KEY, DUMP_KOREAN_KEY)
                    .filter { it + 16 <= bytes.size }.map { bytes.copyOfRange(it, it + 16) }
            else -> emptyList()
        } + if (ConsoleKeyFiles.isText(bytes)) KEY.findAll(String(bytes, Charsets.UTF_8)).map { it.value.hexBytes() }.toList() else emptyList()
        return candidates.mapNotNull { key -> nameOf(key)?.let { it to key.hex() } }.toMap()
    }

    fun format(keys: Map<String, String>): String = keys.entries.joinToString("") { "${it.key}=${it.value}\n" }
}
