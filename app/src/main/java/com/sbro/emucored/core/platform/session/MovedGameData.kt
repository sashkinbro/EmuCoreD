// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.platform.session

import com.sbro.emucored.core.ArchiveGameIdentity
import com.sbro.emucored.core.platform.ConsolePlatform
import java.io.File
import java.net.URLDecoder
import java.nio.file.Files
import java.nio.file.StandardCopyOption
import org.json.JSONObject

/**
 * Saves and quick saves lie in folders named after the address of their game. When the player moves the game to another
 * folder, or adds its folder again, the address is new and the progress seemed lost. On launch the game takes over the
 * folders of its old address, and it never replaces data it already has.
 */
internal class MovedGameData(
    private val filesDirectory: File,
    /** Whether a game still lies at that address: then its data stays with it. */
    private val stillThere: (String) -> Boolean
) {
    /** [known] are addresses of games played before. Returns the address whose data was taken over. */
    fun adopt(platform: ConsolePlatform, identity: String, known: Collection<String>): String? {
        val key = ConsoleSessionStorage.identityKey(identity)
        val adopted = runCatching { takeOver(platform, identity, key, known) }.getOrNull()
        val _ = runCatching { remember(saves(platform, key), identity) }
        return adopted
    }

    private fun takeOver(platform: ConsolePlatform, identity: String, key: String, known: Collection<String>): String? {
        finishMovingStates(platform, identity, key)
        val name = gameName(identity).ifBlank { return null }
        if (hasSaves(platform, key) || hasStates(platform, key)) return null
        val old = (known + rememberedBySaves(platform) + rememberedByStates(platform)).asSequence().distinct()
            .filter { it != identity && gameName(it).equals(name, ignoreCase = true) }
            .map { it to ConsoleSessionStorage.identityKey(it) }
            .filter { (_, oldKey) -> hasSaves(platform, oldKey) || hasStates(platform, oldKey) }
            .filter { (address, _) -> documentOf(address) == documentOf(identity) || !stillThere(address) }
            .maxByOrNull { (_, oldKey) -> lastPlayed(platform, oldKey) } ?: return null
        val (address, oldKey) = old
        if (hasSaves(platform, oldKey)) {
            val target = saves(platform, key)
            // an empty folder of the first launch may be in the way
            target.takeIf(File::isDirectory)?.let { File(it, IDENTITY).delete(); it.delete() }
            Files.move(saves(platform, oldKey).toPath(), target.toPath())
            File(target, IDENTITY).delete()
        }
        if (hasStates(platform, oldKey) && ConsoleStateSlotTransaction.recoverDirectory(states(platform, oldKey))) {
            states(platform, key).delete()
            Files.move(states(platform, oldKey).toPath(), moving(platform, key).toPath())
            finishMovingStates(platform, identity, key)
        }
        return address
    }

    /** Names and descriptions of the quick saves carry the address too. An interrupted move goes on from here. */
    private fun finishMovingStates(platform: ConsolePlatform, identity: String, key: String) {
        val folder = moving(platform, key).takeIf(File::isDirectory) ?: return
        val description = Regex("${platform.id}_[0-9a-f]{64}_slot(\\d+)\\.ecs\\.json")
        folder.listFiles().orEmpty().filter { description.matches(it.name) }.forEach { file ->
            val json = JSONObject(file.readText())
            if (json.optString("gamePath") != identity) {
                val pending = File(folder, "${file.name}.pending")
                pending.writeText(json.put("gamePath", identity).toString())
                replace(pending, file)
            }
        }
        folder.listFiles().orEmpty().forEach { file ->
            val renamed = file.name.replace(Regex("^${platform.id}_[0-9a-f]{64}_"), "${platform.id}_${key}_")
            if (renamed != file.name) replace(file, File(folder, renamed))
        }
        Files.move(folder.toPath(), states(platform, key).toPath())
    }

    private fun replace(from: File, to: File) {
        Files.move(from.toPath(), to.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING)
    }

    private fun remember(folder: File, identity: String) {
        if (!folder.isDirectory) return
        val file = File(folder, IDENTITY)
        if (!file.isFile || file.readText() != identity) file.writeText(identity)
    }

    private fun rememberedBySaves(platform: ConsolePlatform): List<String> =
        folders(File(ConsoleSessionStorage.root(filesDirectory), platform.id)).mapNotNull { folder ->
            File(folder, IDENTITY).takeIf { it.isFile && it.length() <= MAX_ADDRESS }?.readText()
                ?.takeIf { ConsoleSessionStorage.identityKey(it) == folder.name }
        }

    private fun rememberedByStates(platform: ConsolePlatform): List<String> =
        folders(File(ConsoleSessionStorage.stateRoot(filesDirectory), platform.id)).mapNotNull { folder ->
            folder.listFiles().orEmpty().firstOrNull { it.name.endsWith(".ecs.json") && it.length() <= 65_536 }
                ?.let { runCatching { JSONObject(it.readText()).getString("gamePath") }.getOrNull() }
                ?.takeIf { ConsoleSessionStorage.identityKey(it) == folder.name }
        }

    private fun folders(parent: File): List<File> =
        parent.listFiles().orEmpty().filter { it.isDirectory && it.name.matches(Regex("[0-9a-f]{64}")) }

    private fun saves(platform: ConsolePlatform, key: String) =
        File(ConsoleSessionStorage.root(filesDirectory), "${platform.id}/$key")
    private fun states(platform: ConsolePlatform, key: String) =
        File(ConsoleSessionStorage.stateRoot(filesDirectory), "${platform.id}/$key")
    private fun moving(platform: ConsolePlatform, key: String) =
        File(ConsoleSessionStorage.stateRoot(filesDirectory), "${platform.id}/$key.moving")

    private fun hasSaves(platform: ConsolePlatform, key: String) =
        saves(platform, key).listFiles().orEmpty().any { it.name != IDENTITY }
    private fun hasStates(platform: ConsolePlatform, key: String) =
        states(platform, key).listFiles().orEmpty().isNotEmpty()
    private fun lastPlayed(platform: ConsolePlatform, key: String) =
        listOf(saves(platform, key), states(platform, key)).flatMap { it.listFiles().orEmpty().asList() }.maxOf { it.lastModified() }

    companion object {
        const val IDENTITY = "game_address.txt"
        private const val MAX_ADDRESS = 32_768L

        /** The document behind an address of the system file picker; the same file has another address in another tree. */
        internal fun documentOf(address: String): String {
            ArchiveGameIdentity.parse(address)?.let { return documentOf(it.archive) + "!/" + it.entry }
            val document = address.substringAfterLast("/document/", address)
            return if (address.startsWith("content://"))
                runCatching { URLDecoder.decode(document.replace("+", "%2B"), "UTF-8") }.getOrDefault(document)
            else document
        }

        /** Names like "game.iso" say nothing about the game: there its folder counts too. */
        internal fun gameName(address: String): String {
            val parts = documentOf(address).trimEnd('/').split('/', ':').filter(String::isNotBlank)
            val name = parts.lastOrNull() ?: return ""
            return if (PLAIN_NAME.matches(name.substringBeforeLast('.'))) parts.takeLast(2).joinToString("/") else name
        }

        private val PLAIN_NAME = Regex("(game|disc|disk|cd|rom|image|title|main)[ _-]?\\d*", RegexOption.IGNORE_CASE)
    }
}
