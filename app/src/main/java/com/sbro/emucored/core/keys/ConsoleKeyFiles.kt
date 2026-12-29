// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core.keys

import android.content.Context
import android.net.Uri
import com.sbro.emucored.core.CoreFolders
import com.sbro.emucored.core.EmuCoreNative
import com.sbro.emucored.core.N3dsGameMetadataReader
import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.wiiu.WiiUUserFiles
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update

/**
 * The key files of the user's own consoles. The app brings no keys: a file is recognised by the hashes of the keys in
 * it and goes to the core it belongs to. Everything here blocks.
 */
class ConsoleKeyFiles(private val context: Context) {
    enum class State { NONE, PARTIAL, COMPLETE }

    private val n3dsFolder = File(CoreFolders.n3ds(context.filesDir), "sysdata")
    private val wiiFolder = wiiFolder(context)
    private val wiiU = WiiUUserFiles(context)

    fun state(platform: ConsolePlatform): State = when (platform) {
        ConsolePlatform.N3DS -> N3dsKeys.state(storedN3dsKeys(), File(n3dsFolder, BOOT9).readSmall()?.let(N3dsKeys::isBootRom) == true)
        ConsolePlatform.WII -> if ("common" in storedWiiKeys()) State.COMPLETE else State.NONE
        ConsolePlatform.WIIU -> wiiU.keyStatus().let {
            if (it.count == 0 && !it.hasOtp) State.NONE else if (it.commonKey && it.count > 0) State.COMPLETE else State.PARTIAL
        }
        else -> State.NONE
    }

    /** Puts what the chosen file holds in place, whichever console it is for. Returns the consoles that got something. */
    fun import(source: Uri): Set<ConsolePlatform> = import(
        (context.contentResolver.openInputStream(source) ?: throw IOException("Cannot open the file")).use { input ->
            val output = ByteArrayOutputStream()
            val buffer = ByteArray(16 * 1024)
            while (output.size() <= MAX_BYTES) {
                val read = input.read(buffer)
                if (read < 0) break
                output.write(buffer, 0, read)
            }
            if (output.size() > MAX_BYTES) return emptySet()
            output.toByteArray()
        }
    )

    internal fun import(bytes: ByteArray): Set<ConsolePlatform> {
        val found = LinkedHashSet<ConsolePlatform>()
        if (importN3ds(bytes)) found += ConsolePlatform.N3DS
        WiiKeys.inFile(bytes).takeIf { it.isNotEmpty() }?.let { keys ->
            write(File(wiiFolder, WII_KEYS), WiiKeys.format(storedWiiKeys() + keys).toByteArray())
            if (WiiKeys.isConsoleDump(bytes)) write(File(wiiFolder, KEYS_BIN), bytes)
            found += ConsolePlatform.WII
        }
        if (wiiU.importOtp(bytes)) found += ConsolePlatform.WIIU
        else if (ConsolePlatform.N3DS !in found && isText(bytes) && wiiU.importKeys(String(bytes, Charsets.UTF_8), WiiKeys::isOne) != null) {
            found += ConsolePlatform.WIIU
        }
        if (found.isNotEmpty()) changed.update { it + 1 }
        return found
    }

    fun remove(platform: ConsolePlatform) {
        when (platform) {
            ConsolePlatform.N3DS -> {
                listOf(KEYS, OLD_KEYS, BOOT9).forEach { File(n3dsFolder, it).delete() }
                reloadN3ds()
            }
            ConsolePlatform.WII -> listOf(WII_KEYS, KEYS_BIN).forEach { File(wiiFolder, it).delete() }
            ConsolePlatform.WIIU -> wiiU.removeKeys()
            else -> Unit
        }
        changed.update { it + 1 }
    }

    private fun importN3ds(bytes: ByteArray): Boolean {
        when {
            N3dsKeys.isBootRom(bytes) -> write(File(n3dsFolder, BOOT9), bytes)
            N3dsKeys.seedsIn(bytes) != null -> {
                val stored = File(n3dsFolder, SEEDS).readSmall()?.let(N3dsKeys::seedsIn).orEmpty()
                write(File(n3dsFolder, SEEDS), N3dsKeys.formatSeeds(stored + N3dsKeys.seedsIn(bytes).orEmpty()))
                return true // the core reads this file anew for every game
            }
            isText(bytes) -> {
                val keys = N3dsKeys.parse(String(bytes, Charsets.UTF_8))
                if (!N3dsKeys.areGenuine(keys)) return false
                write(File(n3dsFolder, KEYS), N3dsKeys.format(storedN3dsKeys() + keys).toByteArray())
            }
            else -> return false
        }
        reloadN3ds()
        return true
    }

    private fun reloadN3ds() {
        if (EmuCoreNative.isLoaded) { val _ = runCatching { EmuCoreNative.reloadKeys() } }
        N3dsGameMetadataReader.forget()
    }

    private fun storedN3dsKeys(): Map<String, String> = listOf(OLD_KEYS, KEYS)
        .mapNotNull { File(n3dsFolder, it).readSmall() }
        .fold(emptyMap()) { all, bytes -> all + N3dsKeys.parse(String(bytes, Charsets.UTF_8)) }

    private fun storedWiiKeys(): Map<String, String> = listOf(KEYS_BIN, WII_KEYS)
        .mapNotNull { File(wiiFolder, it).readSmall() }
        .fold(emptyMap()) { all, bytes -> all + WiiKeys.inFile(bytes) }

    private fun File.readSmall(): ByteArray? = if (isFile && length() <= MAX_BYTES) readBytes() else null

    private fun write(target: File, bytes: ByteArray) {
        val folder = checkNotNull(target.parentFile)
        check(folder.isDirectory || folder.mkdirs())
        val next = File(folder, target.name + ".new")
        next.writeBytes(bytes)
        check(next.renameTo(target) || (target.delete() && next.renameTo(target)))
    }

    companion object {
        private const val MAX_BYTES = 4 * 1024 * 1024
        private const val KEYS = "keys.txt"
        private const val OLD_KEYS = "aes_keys.txt"
        private const val BOOT9 = "boot9.bin"
        private const val SEEDS = "seeddb.bin"
        private const val WII_KEYS = "wii_keys.txt"
        private const val KEYS_BIN = "keys.bin"

        private val changed = MutableStateFlow(0)
        /** Counts every change, so the library can read the names of encrypted games again. */
        val changes = changed.asStateFlow()

        fun wiiFolder(context: Context): File = File(CoreFolders.gcWii(context.filesDir), "Wii")

        internal fun isText(bytes: ByteArray): Boolean = bytes.isNotEmpty() && bytes.none { it.toInt() == 0 }
    }
}
