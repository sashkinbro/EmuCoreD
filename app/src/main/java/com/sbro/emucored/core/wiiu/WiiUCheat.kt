// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import java.io.File
import java.security.MessageDigest

/**
 * A cheat for a Wii U game: a change to the game's code in the notation of ECD's graphic packs, with the values it uses.
 * Several cheats may share one [patch] and differ in what they set, like the switches of one menu.
 *
 * ```
 * [Set]            what this cheat chooses
 * $lives = 99
 * [Default]        every value the patch reads
 * $lives = 1
 * [Patch]
 * 0x02D452A4 = nop
 * ```
 */
data class WiiUCheat(val chosen: Map<String, String>, val defaults: Map<String, String>, val patch: String) {
    companion object {
        const val FORMAT = "wiiu-patch"
        private val VALUE = Regex("""(\$\w+)\s*(?::\s*(\w+))?\s*=\s*(\S.*)""")
        private val VARIABLE = Regex("""\$\w+""")

        /** Null when the text is not such a cheat, or its patch reads a value that nobody gives. */
        fun parse(text: String): WiiUCheat? {
            val chosen = LinkedHashMap<String, String>()
            val defaults = LinkedHashMap<String, String>()
            var into: MutableMap<String, String>? = null
            val lines = text.replace("\r\n", "\n").split("\n")
            for ((index, line) in lines.withIndex()) {
                when (val part = line.trim()) {
                    "" -> Unit
                    "[Set]" -> into = chosen
                    "[Default]" -> into = defaults
                    "[Patch]" -> {
                        val patch = lines.drop(index + 1).joinToString("\n").trim()
                        val known = chosen.keys + defaults.keys
                        val read = patch.lineSequence().flatMap { VARIABLE.findAll(it.substringBefore(';').substringBefore('#')) }.map { it.value }
                        return if ("moduleMatches" in patch && read.all(known::contains)) WiiUCheat(chosen, defaults, patch) else null
                    }
                    else -> {
                        val (name, type, value) = VALUE.matchEntire(part)?.destructured ?: return null
                        (into ?: return null)[name] = if (type.isEmpty()) value else "$type|$value"
                    }
                }
            }
            return null
        }

        /** One cheat per patch. The same code cannot be changed twice, so what the cheats of one patch choose is put together. */
        fun merge(cheats: List<WiiUCheat>): List<WiiUCheat> = cheats.groupBy { it.patch to it.defaults }.map { (shared, same) ->
            WiiUCheat(same.fold(emptyMap()) { all, one -> all + one.chosen }, shared.second, shared.first)
        }

        /** Writes each cheat as a pack the core can read, in a folder named after what it holds. */
        fun write(directory: File, cheats: List<WiiUCheat>): List<File> = cheats.map { cheat ->
            val rules = buildString {
                append("[Definition]\ntitleIds = *\nname = Cheat\npath = \"Cheats/Cheat\"\nversion = 6\n\n[Default]\n")
                (cheat.defaults + cheat.chosen).forEach { (name, value) ->
                    append(if ('|' in value) "$name:${value.replace("|", " = ")}\n" else "$name = $value\n")
                }
            }
            val name = MessageDigest.getInstance("SHA-256").digest((rules + cheat.patch).toByteArray())
                .take(12).joinToString("") { "%02x".format(it) }
            File(directory, name).also { folder ->
                val patch = File(folder, "patch_cheat.asm")
                if (!patch.isFile) {
                    check(folder.isDirectory || folder.mkdirs())
                    File(folder, "rules.txt").writeText(rules)
                    patch.writeText(cheat.patch + "\n")
                }
            }
        }
    }
}
