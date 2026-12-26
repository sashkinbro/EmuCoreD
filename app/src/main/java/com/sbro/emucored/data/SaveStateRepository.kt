// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.data

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import com.sbro.emucored.core.DocumentPathResolver
import com.sbro.emucored.core.EmulatorBridge
import com.sbro.emucored.core.EmulatorStorage
import com.sbro.emucored.core.NativeApp
import com.sbro.emucored.core.platform.session.ConsoleSessionStorage
import com.sbro.emucored.core.platform.session.ConsoleStateSlotTransaction
import kotlinx.coroutines.flow.first
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.io.InputStream
import java.security.MessageDigest
import java.util.Locale
import java.util.UUID
import java.util.zip.ZipEntry
import java.util.zip.ZipFile
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream

private const val AUTO_SAVE_SLOT = 0
private val SAVE_STATE_SLOTS = 0..10
private val DS_STATE_FILE_REGEX = Regex("""^slot(\d{1,2})\.dss$""", RegexOption.IGNORE_CASE)
/** Core save-state files: `<16 hex title id>.<slot>.cst`. */
private val SAVE_STATE_FILE_REGEX = Regex("""^([0-9A-F]{16})\.(\d{2})\.cst$""", RegexOption.IGNORE_CASE)
/** Core save-state header magic ("CST" + 0x1B); the core writes a 256 byte header. */
private val SAVE_STATE_HEADER_MAGIC = byteArrayOf('C'.code.toByte(), 'S'.code.toByte(), 'T'.code.toByte(), 0x1B)
private const val SAVE_STATE_HEADER_BYTES = 256
private const val MAX_IMPORT_FILE_BYTES = 1_073_741_824L
private const val MAX_IMPORT_ARCHIVE_BYTES = 4_294_967_296L
private const val MAX_IMPORT_CANDIDATES = 500

enum class SaveStateImportFormat {
    CURRENT,
    UNKNOWN
}

data class SaveStateImportCandidate(
    val sourceEntryName: String?,
    val originalFileName: String,
    val targetFileName: String,
    val targetSlot: Int,
    val serial: String?,
    val format: SaveStateImportFormat,
    val sizeBytes: Long,
    val platform: GamePlatform? = null,
    val gamePath: String? = null,
    val metadataJson: String? = null,
    val checksum: String? = null,
    val sourcePreviewEntry: String? = null,
    val previewChecksum: String? = null,
    val targetRelativePath: String? = null
)

data class SaveStateImportPreview(
    val stagedFilePath: String,
    val displayName: String,
    val candidates: List<SaveStateImportCandidate>,
    val skippedCount: Int,
    val incompatibleCount: Int
) {
    val importableCount: Int get() = candidates.size
}

data class SaveStateImportResult(
    val importedCount: Int,
    val failedCount: Int
) {
    val isSuccess: Boolean get() = importedCount > 0 && failedCount == 0
}

internal data class ParsedExternalSaveStateName(
    val serial: String,
    val crc: String?,
    val slot: Int
)

internal fun parseExternalSaveStateName(fileName: String): ParsedExternalSaveStateName? {
    val cleanName = fileName.substringAfterLast('/').substringAfterLast('\\')
    val match = SAVE_STATE_FILE_REGEX.matchEntire(cleanName) ?: return null
    return ParsedExternalSaveStateName(
        serial = match.groupValues[1].normalizeSaveStateSerialKey() ?: return null,
        crc = null,
        slot = match.groupValues[2].toIntOrNull()?.takeIf { it in SAVE_STATE_SLOTS } ?: return null
    )
}

internal fun saveStateFormatForVersion(version: Int?): SaveStateImportFormat {
    return if (version != null) SaveStateImportFormat.CURRENT
    else SaveStateImportFormat.UNKNOWN
}

internal fun allocateSaveStateSlot(preferred: Int?, occupied: Set<Int>): Int? {
    if (preferred != null && preferred in SAVE_STATE_SLOTS && preferred !in occupied) return preferred
    return (1..10).firstOrNull { it !in occupied }
}

internal fun findFallbackSaveStateFile(
    files: Array<out File>,
    gameSerial: String?,
    slot: Int
): File? {
    val normalizedSerial = gameSerial.normalizeSaveStateSerialKey() ?: return null
    return files.asSequence()
        .filter(File::isFile)
        .mapNotNull { file ->
            val match = SAVE_STATE_FILE_REGEX.matchEntire(file.name) ?: return@mapNotNull null
            val serial = match.groupValues[1].normalizeSaveStateSerialKey() ?: return@mapNotNull null
            val fileSlot = match.groupValues[2].toIntOrNull() ?: return@mapNotNull null
            file.takeIf { serial == normalizedSerial && fileSlot == slot }
        }
        .maxByOrNull(File::lastModified)
}

private fun String?.normalizeSaveStateSerialKey(): String? {
    if (this.isNullOrBlank()) return null
    val cleanSerial = trim().uppercase(Locale.ROOT)
    if (cleanSerial.matches(Regex("[0-9A-F]{16}"))) return cleanSerial
    val regex = Regex("([A-Z]{4})[^A-Z0-9]*([0-9]{3})[^A-Z0-9]*([0-9]{2})")
    val altRegex = Regex("([A-Z]{4})[^A-Z0-9]*([0-9]{5})")
    regex.find(cleanSerial)?.let { match ->
        return "${match.groupValues[1]}-${match.groupValues[2]}${match.groupValues[3]}"
    }
    altRegex.find(cleanSerial)?.let { match ->
        return "${match.groupValues[1]}-${match.groupValues[2]}"
    }
    return cleanSerial.replace(Regex("[^A-Z0-9_-]"), "").takeIf { it.isNotBlank() }
}

data class SaveStateSlotInfo(
    val slot: Int,
    val exists: Boolean,
    val absolutePath: String?,
    val fileName: String?,
    val sizeBytes: Long,
    val lastModified: Long,
    val isAutoSave: Boolean = slot == AUTO_SAVE_SLOT
)

data class SaveStateEntryInfo(
    val absolutePath: String,
    val fileName: String,
    val serial: String,
    val crc: String?,
    val slot: Int,
    val sizeBytes: Long,
    val lastModified: Long,
    val gamePath: String?,
    val gameTitle: String,
    val coverArtPath: String?,
    val isAutoSave: Boolean = slot == AUTO_SAVE_SLOT,
    val platform: GamePlatform? = null
) {
    val canLoad: Boolean get() = !gamePath.isNullOrBlank()
}

class SaveStateRepository(private val context: Context) {

    private val gameRepository = GameRepository()
    private val gameLibraryCacheRepository = GameLibraryCacheRepository(context)
    private val coverArtRepository = CoverArtRepository(context)
    private val preferences = AppPreferences(context)
    private val consoleIndex = ConsoleSaveStateIndex(context.filesDir)

    fun listSlots(
        gamePath: String,
        gameSerial: String? = null,
        gameTitle: String? = null
    ): List<SaveStateSlotInfo> {
        val platform = platformForGame(gamePath)
        if (platform == GamePlatform.NDS || platform?.let { it !in setOf(GamePlatform.N3DS, GamePlatform.NDS) } == true) {
            val dsEntries = (if (platform == GamePlatform.NDS) listDsEntries(gamePath, gameTitle, gameSerial)
                else listConsoleEntries(gamePath)).associateBy { it.slot }
            return SAVE_STATE_SLOTS.map { slot ->
                val entry = dsEntries[slot]
                SaveStateSlotInfo(
                    slot = slot,
                    exists = entry != null,
                    absolutePath = entry?.absolutePath,
                    fileName = entry?.fileName,
                    sizeBytes = entry?.sizeBytes ?: 0L,
                    lastModified = entry?.lastModified ?: 0L
                )
            }
        }
        ConsoleStateSlotTransaction.recoverDirectory(saveStatesDir())
        val saveStateFiles = saveStatesDir().listFiles().orEmpty()
        return SAVE_STATE_SLOTS.map { slot ->
            val path = runCatching { NativeApp.getSaveStatePathForFile(gamePath, slot) }.getOrNull()
            val file = resolveSaveStateFile(
                nativePath = path,
                saveStateFiles = saveStateFiles,
                gameSerial = gameSerial,
                slot = slot
            )?.takeIf { SaveStateFileIntegrity.validate(it, GamePlatform.N3DS) }
            SaveStateSlotInfo(
                slot = slot,
                exists = file?.exists() == true,
                absolutePath = file?.absolutePath,
                fileName = file?.name,
                sizeBytes = file?.takeIf(File::exists)?.length() ?: 0L,
                lastModified = file?.takeIf(File::exists)?.lastModified() ?: 0L
            )
        }
    }

    private fun resolveSaveStateFile(
        nativePath: String?,
        saveStateFiles: Array<out File>,
        gameSerial: String?,
        slot: Int
    ): File? {
        nativePath?.let(::File)?.takeIf(File::exists)?.let { return it }
        // GameList can still be warming up after a cold launch. The library already knows the
        // serial, so use it to locate the slot without waiting for native metadata discovery.
        return findFallbackSaveStateFile(saveStateFiles, gameSerial, slot)
    }

    fun findLatestSlot(gamePath: String, gameSerial: String? = null): Int? {
        return listSlots(gamePath, gameSerial)
            .filter { it.exists }
            .maxByOrNull { it.lastModified }
            ?.slot
    }

    fun listEntries(
        filterGamePath: String? = null,
        filterGameTitle: String? = null,
        filterGameSerial: String? = null
    ): List<SaveStateEntryInfo> {
        val consoleEntries = if (filterGamePath.isNullOrBlank()) {
            listAllEntriesFast() + listDsEntries() + listConsoleEntries()
        } else {
            when (platformForGame(filterGamePath)) {
                GamePlatform.NDS -> listDsEntries(filterGamePath, filterGameTitle, filterGameSerial)
                GamePlatform.N3DS, null -> listEntriesForGame(filterGamePath, filterGameTitle, filterGameSerial)
                else -> listConsoleEntries(filterGamePath)
            }
        }
        return consoleEntries.distinctBy { it.absolutePath }
            .sortedWith(
                compareByDescending<SaveStateEntryInfo> { it.lastModified }
                    .thenBy { it.gameTitle.lowercase(Locale.ROOT) }
                    .thenBy { it.slot }
            )
    }

    suspend fun enrichGlobalEntries(entries: List<SaveStateEntryInfo>): List<SaveStateEntryInfo> {
        if (entries.isEmpty()) return entries
        val libraryIndex = loadLibraryIndex()
        val unresolvedSlots = entries.asSequence()
            .filter { it.gamePath == null && it.platform == GamePlatform.N3DS }
            .map { it.slot }
            .toSet()
        val savePathToGame = HashMap<String, GameItem>()
        if (unresolvedSlots.isNotEmpty()) {
            libraryIndex.allGames.filter { it.platform == GamePlatform.N3DS }.forEach { game ->
                if (game.path.isBlank()) return@forEach
                unresolvedSlots.forEach { slot ->
                    val expected = runCatching {
                        NativeApp.getSaveStatePathForFile(game.path, slot)
                    }.getOrNull()
                    if (!expected.isNullOrBlank()) {
                        savePathToGame[expected.lowercase(Locale.ROOT)] = game
                    }
                }
            }
        }
        return entries.map { entry ->
            if (entry.gamePath != null && !entry.coverArtPath.isNullOrBlank()) {
                entry
            } else {
                val match = entry.gamePath?.let(libraryIndex.byPath::get)
                    ?: libraryIndex.findBestMatch(serial = entry.serial, titleHint = entry.gameTitle, platform = entry.platform)
                    ?: savePathToGame[entry.absolutePath.lowercase(Locale.ROOT)]
                if (match == null) {
                    entry
                } else {
                    entry.copy(
                        gamePath = match.path,
                        gameTitle = match.title,
                        // The save knows its console; a recent game may only guess it.
                        platform = entry.platform ?: match.platform,
                        coverArtPath = match.coverArtPath ?: entry.coverArtPath
                    )
                }
            }
        }
    }

    private fun platformForGame(path: String): GamePlatform? = GamePlatform.forPath(path)
        ?: PerGameSettingsRepository(context).get(path)?.gamePlatform
        ?: consoleIndex.entries(path).firstOrNull()?.platform

    private fun listConsoleEntries(gamePath: String? = null): List<SaveStateEntryInfo> =
        consoleIndex.entries(gamePath).map { record ->
            SaveStateEntryInfo(record.file.absolutePath, record.file.name, record.platform.console.id.uppercase(Locale.ROOT),
                null, record.slot, record.file.length(), record.file.lastModified(), record.gamePath, record.title,
                record.metadata.optString("coverArtPath").takeIf { it.isNotBlank() && File(it).isFile }
                    ?: coverArtRepository.findCachedCoverPath(null, title = record.title, platform = record.platform),
                record.slot == AUTO_SAVE_SLOT, record.platform)
        }

    fun deleteEntry(entry: SaveStateEntryInfo): Boolean {
        if (!managedStateFile(File(entry.absolutePath))) return false
        if (entry.fileName.endsWith(".ecs")) return ConsoleStateSlotTransaction.delete(File(entry.absolutePath))
        val deleted = runCatching {
            File(entry.absolutePath).takeIf(File::exists)?.delete() == true
        }.getOrDefault(false)
        if (deleted) {
            val _ = runCatching { File("${entry.absolutePath}.png").delete() }
            val _ = runCatching { File("${entry.absolutePath}.json").delete() }
        }
        return deleted
    }

    fun backupEntries(entries: List<SaveStateEntryInfo>, destination: Uri): Boolean = runCatching {
        if (entries.isEmpty()) return@runCatching false
        context.contentResolver.openOutputStream(destination)?.use { output ->
            SaveStateArchive(context.filesDir, saveStatesDir()).write(entries, output)
        } != null
    }.getOrDefault(false)

    fun analyzeImport(
        source: Uri,
        gamePath: String? = null,
        gameSerial: String? = null
    ): SaveStateImportPreview {
        val displayName = readDisplayName(source)
        val importDir = importCacheDir()
        val stagedFile = File(importDir, "save-import-${UUID.randomUUID()}.bin")
        try {
            context.contentResolver.openInputStream(source)?.use { input ->
                stagedFile.outputStream().use { output ->
                    input.copyBoundedTo(output, MAX_IMPORT_ARCHIVE_BYTES)
                }
            } ?: error("Unable to open the selected file")

            val archive = SaveStateArchive(context.filesDir, saveStatesDir())
            val modern = runCatching { ZipFile(stagedFile).use(archive::recognizes) }.getOrDefault(false)
            if (modern) return archive.preview(stagedFile, displayName, gamePath,
                gamePath?.let(::platformForGame), gameSerial)

            val detectedVersion = readCoreSaveStateHeader(stagedFile.inputStream())
            val rawCandidates = if (detectedVersion != null) {
                listOf(
                    RawImportCandidate(
                        entryName = null,
                        fileName = displayName,
                        sizeBytes = stagedFile.length(),
                        version = detectedVersion
                    )
                )
            } else {
                ZipFile(stagedFile).use { zip ->
                    collectArchiveCandidates(zip)
                }
            }

            return buildImportPreview(
                stagedFile = stagedFile,
                displayName = displayName,
                rawCandidates = rawCandidates,
                gamePath = gamePath,
                gameSerial = gameSerial
            )
        } catch (error: Throwable) {
            stagedFile.delete()
            throw error
        }
    }

    fun importStates(preview: SaveStateImportPreview, onFailure: (Throwable) -> Unit = {}): SaveStateImportResult {
        val stagedFile = File(preview.stagedFilePath)
        val importDir = importCacheDir().canonicalFile
        require(stagedFile.canonicalFile.parentFile == importDir) { "Invalid staged import path" }
        if (!stagedFile.isFile) return SaveStateImportResult(importedCount = 0, failedCount = preview.candidates.size)

        if (preview.candidates.any { it.platform != null }) {
            return try {
                require(preview.candidates.all { it.platform != null })
                SaveStateArchive(context.filesDir, saveStatesDir()).importStates(stagedFile, preview.candidates, onFailure)
            } finally { stagedFile.delete() }
        }
        var imported = 0
        var failed = 0
        try {
            val importCandidate: (SaveStateImportCandidate, ZipFile?) -> Unit = { candidate, zip ->
                    require(candidate.targetFileName == File(candidate.targetFileName).name &&
                        parseExternalSaveStateName(candidate.targetFileName) != null) { "Invalid target state name" }
                    val target = File(saveStatesDir(), candidate.targetFileName)
                    if (target.exists()) {
                        failed++
                    } else {
                        val temporary = File(target.parentFile, ".${target.name}.${UUID.randomUUID()}.importing")
                        val success = runCatching {
                            target.parentFile?.mkdirs()
                            val input = candidate.sourceEntryName?.let { entryName ->
                                requireNotNull(zip) { "Archive was not opened" }
                                zip.getEntry(entryName)?.let(zip::getInputStream)
                            } ?: stagedFile.inputStream()
                            requireNotNull(input) { "Save-state entry disappeared" }.use { source ->
                                temporary.outputStream().use { output ->
                                    source.copyBoundedTo(output, MAX_IMPORT_FILE_BYTES)
                                }
                            }
                            check(readCoreSaveStateHeader(temporary.inputStream()) != null) {
                                "Invalid core save state"
                            }
                            check(SaveStateFileIntegrity.validate(temporary, GamePlatform.N3DS) &&
                                parseExternalSaveStateName(target.name)?.serial == SaveStateFileIntegrity.n3dsTitleId(temporary)) {
                                "Invalid or foreign 3DS save state"
                            }
                            check(!target.exists()) { "Target slot is no longer empty" }
                            check(temporary.renameTo(target)) { "Unable to finalize imported save state" }
                        }.isSuccess
                        if (success) imported++ else {
                            temporary.delete()
                            failed++
                        }
                    }
            }
            if (preview.candidates.all { it.sourceEntryName == null }) {
                preview.candidates.forEach { importCandidate(it, null) }
            } else {
                ZipFile(stagedFile).use { zip -> preview.candidates.forEach { importCandidate(it, zip) } }
            }
        } finally {
            stagedFile.delete()
        }
        return SaveStateImportResult(importedCount = imported, failedCount = failed)
    }

    fun discardImport(preview: SaveStateImportPreview?) {
        val path = preview?.stagedFilePath ?: return
        val _ = runCatching {
            val file = File(path).canonicalFile
            if (file.parentFile == importCacheDir().canonicalFile) file.delete()
        }
    }

    private fun buildImportPreview(
        stagedFile: File,
        displayName: String,
        rawCandidates: List<RawImportCandidate>,
        gamePath: String?,
        gameSerial: String?
    ): SaveStateImportPreview {
        val occupiedNames = saveStatesDir().listFiles().orEmpty().filter(File::isFile).mapTo(mutableSetOf()) { it.name }
        val occupiedSlots = if (gamePath.isNullOrBlank()) {
            mutableMapOf<String, MutableSet<Int>>()
        } else {
            mutableMapOf("selected" to listSlots(gamePath, gameSerial).filter { it.exists }.mapTo(mutableSetOf()) { it.slot })
        }
        val normalizedGameSerial = gameSerial.normalizeSaveStateSerialKey()
        var skipped = 0
        var incompatible = 0
        val candidates = mutableListOf<SaveStateImportCandidate>()

        rawCandidates.take(MAX_IMPORT_CANDIDATES).forEach { raw ->
            val format = saveStateFormatForVersion(raw.version)
            if (format == SaveStateImportFormat.UNKNOWN || raw.sizeBytes !in 1..MAX_IMPORT_FILE_BYTES) {
                incompatible++
                return@forEach
            }
            val parsed = parseExternalSaveStateName(raw.fileName)
            if (normalizedGameSerial != null && parsed?.serial != null && parsed.serial != normalizedGameSerial) {
                skipped++
                return@forEach
            }

            val slotKey = if (gamePath.isNullOrBlank()) {
                parsed?.serial
            } else {
                "selected"
            }
            if (slotKey == null) {
                skipped++
                return@forEach
            }
            val slots = occupiedSlots.getOrPut(slotKey) {
                occupiedNames.mapNotNullTo(mutableSetOf()) { existing ->
                    parseExternalSaveStateName(existing)?.takeIf { it.serial == slotKey }?.slot
                }
            }
            val targetSlot = allocateSaveStateSlot(parsed?.slot, slots)
            if (targetSlot == null) {
                skipped++
                return@forEach
            }
            val targetName = if (!gamePath.isNullOrBlank()) {
                runCatching { NativeApp.getSaveStatePathForFile(gamePath, targetSlot) }
                    .getOrNull()
                    ?.let(::File)
                    ?.name
                    ?.takeIf { it.endsWith(".cst", ignoreCase = true) }
                    ?: parsed?.let { "${it.serial}.${targetSlot.toString().padStart(2, '0')}.cst" }
            } else {
                parsed?.let { "${it.serial}.${targetSlot.toString().padStart(2, '0')}.cst" }
            }
            if (targetName.isNullOrBlank() || targetName in occupiedNames) {
                skipped++
                return@forEach
            }
            occupiedNames += targetName
            slots += targetSlot
            candidates += SaveStateImportCandidate(
                sourceEntryName = raw.entryName,
                originalFileName = raw.fileName,
                targetFileName = targetName,
                targetSlot = targetSlot,
                serial = parsed?.serial ?: normalizedGameSerial,
                format = format,
                sizeBytes = raw.sizeBytes
            )
        }
        skipped += (rawCandidates.size - MAX_IMPORT_CANDIDATES).coerceAtLeast(0)

        return SaveStateImportPreview(
            stagedFilePath = stagedFile.absolutePath,
            displayName = displayName,
            candidates = candidates,
            skippedCount = skipped,
            incompatibleCount = incompatible
        )
    }

    private fun collectArchiveCandidates(zip: ZipFile): List<RawImportCandidate> {
        return zip.entries().asSequence()
            .filterNot(ZipEntry::isDirectory)
            .filter { entry ->
                val normalized = entry.name.replace('\\', '/').trimStart('/')
                 normalized.startsWith("slots/", ignoreCase = true) &&
                     normalized.endsWith(".cst", ignoreCase = true)
             }
             .take(MAX_IMPORT_CANDIDATES + 1)
             .map { entry ->
                val version = zip.getInputStream(entry).use(::readCoreSaveStateHeader)
                RawImportCandidate(
                    entryName = entry.name,
                    fileName = entry.name.substringAfterLast('/').substringAfterLast('\\'),
                    sizeBytes = entry.size,
                    version = version
                )
            }
            .toList()
    }

    private fun readDisplayName(uri: Uri): String {
        return runCatching {
            context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { cursor ->
                if (cursor.moveToFirst()) cursor.getString(0) else null
            }
        }.getOrNull()?.takeIf { it.isNotBlank() } ?: uri.lastPathSegment?.substringAfterLast('/') ?: "save-state.cst"
    }

    private fun importCacheDir(): File = File(context.cacheDir, "save-state-imports").apply { mkdirs() }

    private data class RawImportCandidate(
        val entryName: String?,
        val fileName: String,
        val sizeBytes: Long,
        val version: Int?
    )

    fun getPreviewImagePath(entry: SaveStateEntryInfo): String? =
        getPreviewImagePath(File(entry.absolutePath))

    fun getPreviewImagePath(saveFile: File): String? {
        if (!saveFile.exists()) return null

        val sidecar = File("${saveFile.absolutePath}.png")
        if (sidecar.lastModified() >= saveFile.lastModified() && SaveStateArchive.validPng(sidecar)) return sidecar.absolutePath

        val previewDir = File(context.cacheDir, "save-previews").apply { mkdirs() }
        val previewFile = File(previewDir, "${saveFile.absolutePath.sha1()}.png")
        if (previewFile.lastModified() >= saveFile.lastModified() && SaveStateArchive.validPng(previewFile)) {
            return previewFile.absolutePath
        }

        return null
    }
    private fun managedStateFile(file: File): Boolean = runCatching {
        file.extension.lowercase(Locale.ROOT) in setOf("cst", "dss", "ecs") &&
            listOf(saveStatesDir(), File(context.filesDir, "ds/states"), ConsoleSessionStorage.stateRoot(context.filesDir))
                .any { file.canonicalPath.startsWith(it.canonicalPath + File.separator) }
    }.getOrDefault(false)
    private fun listDsEntries(
        filterGamePath: String? = null,
        filterGameTitle: String? = null,
        filterGameSerial: String? = null
    ): List<SaveStateEntryInfo> {
        val root = File(context.filesDir, "ds/states")
        if (!root.isDirectory) return emptyList()
        val expectedPath = filterGamePath?.let(::normalizeStatePathKey)
        val expectedSerial = filterGameSerial.normalizeSaveStateSerialKey()
        val expectedTitle = filterGameTitle?.let(::normalizeTitleKey)
        val entries = mutableListOf<SaveStateEntryInfo>()
        root.listFiles().orEmpty().forEach { gameDir ->
            if (!gameDir.isDirectory) return@forEach
            if (!ConsoleStateSlotTransaction.recoverDirectory(gameDir)) return@forEach
            gameDir.listFiles().orEmpty().forEach { file ->
                val match = DS_STATE_FILE_REGEX.matchEntire(file.name) ?: return@forEach
                if (!file.isFile) return@forEach
                val slot = match.groupValues[1].toIntOrNull() ?: return@forEach
                if (slot !in SAVE_STATE_SLOTS || !SaveStateFileIntegrity.validate(file, GamePlatform.NDS)) return@forEach
                val metadata = runCatching {
                    JSONObject(File("${file.absolutePath}.json").readText())
                }.getOrNull()
                val gamePath = metadata?.optString("gamePath").orEmpty()
                    .takeIf { it.isNotBlank() }
                val title = metadata?.optString("title").orEmpty()
                    .takeIf { it.isNotBlank() }
                    ?: gameDir.name
                val serial = metadata?.optString("serial").orEmpty()
                    .takeIf { it.isNotBlank() }
                val pathMatches = expectedPath != null &&
                    normalizeStatePathKey(gamePath.orEmpty()) == expectedPath
                val serialMatches = expectedSerial != null &&
                    serial.normalizeSaveStateSerialKey() == expectedSerial
                val titleMatches = expectedTitle != null &&
                    normalizeTitleKey(title) == expectedTitle
                // A supplied identity is authoritative; matching titles/serials must not mix two ROM paths.
                if ((expectedPath != null && !pathMatches) ||
                    (expectedPath == null && (expectedSerial != null || expectedTitle != null) && !serialMatches && !titleMatches)) {
                    return@forEach
                }
                val coverPath = metadata?.optString("coverArtPath").orEmpty()
                    .takeIf { it.isNotBlank() && File(it).isFile }
                    ?: coverArtRepository.findCachedCoverPath(
                        serial,
                        title = title,
                        platform = GamePlatform.NDS
                    )
                entries += SaveStateEntryInfo(
                    absolutePath = file.absolutePath,
                    fileName = file.name,
                    serial = serial ?: "NDS",
                    crc = null,
                    slot = slot,
                    sizeBytes = file.length(),
                    lastModified = file.lastModified(),
                    gamePath = gamePath,
                    gameTitle = title,
                    coverArtPath = coverPath,
                    isAutoSave = slot == AUTO_SAVE_SLOT,
                    platform = GamePlatform.NDS
                )
            }
        }
        return entries
    }

    private fun normalizeStatePathKey(path: String): String =
        path.trim().removePrefix("!").replace('\\', '/')

    private fun listAllEntriesFast(): List<SaveStateEntryInfo> {
        if (!ConsoleStateSlotTransaction.recoverDirectory(saveStatesDir())) return emptyList()
        val files = saveStatesDir()
            .listFiles()
            .orEmpty()
            .filter { it.isFile && isPrimarySaveState(it.name) }

        return files.mapNotNull { file ->
            if (!SaveStateFileIntegrity.validate(file, GamePlatform.N3DS)) return@mapNotNull null
            val parsed = parseSaveStateName(file.name) ?: return@mapNotNull null
            parsed.toFastEntry(file)
        }.sortedWith(
            compareByDescending<SaveStateEntryInfo> { it.lastModified }
                .thenBy { it.gameTitle.lowercase(Locale.ROOT) }
                .thenBy { it.slot }
        )
    }

    private fun saveStatesDir(): File {
        return EmulatorStorage.saveStatesDir(context, preferences.getEmulatorDataPathSync())
    }

    private fun listEntriesForGame(
        gamePath: String,
        gameTitle: String?,
        gameSerial: String?
    ): List<SaveStateEntryInfo> {
        if (GamePlatform.fromFileName(gamePath) == GamePlatform.NDS) {
            return listDsEntries(gamePath, gameTitle, gameSerial)
                .sortedByDescending { it.lastModified }
        }
        val fallbackInfo = resolveFallbackGameInfo(gamePath, gameTitle, gameSerial)
        val targetSerial = fallbackInfo.serial

        return listSlots(gamePath, targetSerial)
            .filter { it.exists }
            .mapNotNull { slot ->
                val file = slot.absolutePath?.let(::File)?.takeIf(File::exists) ?: return@mapNotNull null
                val absolutePath = file.absolutePath

                val parsed = parseSaveStateName(file.name)
                val serialKey = parsed?.serial ?: targetSerial ?: return@mapNotNull null
                SaveStateEntryInfo(
                    absolutePath = absolutePath,
                    fileName = file.name,
                    serial = serialKey,
                    crc = parsed?.crc,
                    slot = slot.slot,
                    sizeBytes = slot.sizeBytes,
                    lastModified = slot.lastModified,
                    gamePath = gamePath,
                    gameTitle = fallbackInfo.title,
                    coverArtPath = fallbackInfo.coverArtPath
                        ?: coverArtRepository.findCachedCoverPath(serialKey),
                    isAutoSave = slot.isAutoSave,
                    platform = GamePlatform.N3DS
                )
            }
            .sortedByDescending { it.lastModified }
    }

    private suspend fun loadLibraryIndex(): LibraryIndex {
        val libraryPaths = preferences.gamePaths.first()
        val cachedLibraryGames = when {
            libraryPaths.isEmpty() -> emptyList()
            else -> gameLibraryCacheRepository.loadSnapshot(GameLibraryCacheRepository.libraryKey(libraryPaths)).games
        }
        val recentGames = preferences.recentGames.first().map { recent ->
            GameItem(
                title = recent.title.ifBlank { recent.path.substringAfterLast('/').substringBeforeLast('.') },
                path = recent.path,
                fileName = recent.path.substringAfterLast('/'),
                fileSize = 0L,
                lastModified = recent.lastPlayedAt,
                coverArtPath = null,
                serial = recent.serial,
                platform = GamePlatform.forPath(recent.path)
                    ?: cachedLibraryGames.firstOrNull { it.path == recent.path }?.platform
                    ?: PerGameSettingsRepository(context).get(recent.path)?.gamePlatform
                    ?: GamePlatform.N3DS
            )
        }
        val libraryGames = (recentGames + cachedLibraryGames)
            .distinctBy { it.path }

        val bySerial = linkedMapOf<String, GameItem>()
        val byTitle = linkedMapOf<String, MutableList<GameItem>>()
        val byPath = linkedMapOf<String, GameItem>()

        libraryGames.forEach { game ->
            byPath[game.path] = game
            game.serial.normalizeSerialKey()?.let { serial ->
                bySerial.putIfAbsent(serial, game)
            }
            normalizeTitleKey(game.title)?.let { key ->
                byTitle.getOrPut(key) { mutableListOf() }.add(game)
            }
        }

        return LibraryIndex(
            bySerial = bySerial,
            byTitle = byTitle,
            byPath = byPath,
            allGames = libraryGames
        )
    }

    private fun resolveFallbackGameInfo(
        gamePath: String,
        gameTitle: String?,
        gameSerial: String? = null
    ): FallbackGameInfo {
        val resolvedPath = DocumentPathResolver.resolveFilePath(context, gamePath) ?: gamePath
        val metadata = runCatching { EmulatorBridge.getGameMetadata(resolvedPath) }.getOrNull()
        val normalizedSerial = gameSerial.normalizeSerialKey() ?: metadata?.serial.normalizeSerialKey()
        val cleanPassedTitle = gameTitle.takeIf(::isUsableTitle)
        val cleanMetadataTitle = metadata?.title?.takeIf(::isUsableTitle)
        val title = when {
            cleanPassedTitle != null -> cleanPassedTitle
            cleanMetadataTitle != null -> cleanMetadataTitle
            else -> DocumentPathResolver.getDisplayName(context, gamePath).substringBeforeLast('.')
        }.ifBlank { DocumentPathResolver.getDisplayName(context, gamePath).substringBeforeLast('.') }
        val coverArtPath = gameRepository.findCoverForGame(
            path = gamePath,
            context = context,
            serial = normalizedSerial,
            title = title
        ) ?: coverArtRepository.findCachedCoverPath(normalizedSerial)
        return FallbackGameInfo(
            serial = normalizedSerial,
            title = title,
            coverArtPath = coverArtPath
        )
    }

    private fun ParsedSaveStateName.toFastEntry(file: File): SaveStateEntryInfo {
        val resolvedTitle = serial
        return SaveStateEntryInfo(
            absolutePath = file.absolutePath,
            fileName = file.name,
            serial = serial,
            crc = crc,
            slot = slot,
            sizeBytes = file.length(),
            lastModified = file.lastModified(),
            gamePath = null,
            gameTitle = resolvedTitle,
            coverArtPath = coverArtRepository.findCachedCoverPath(serial),
            isAutoSave = slot == AUTO_SAVE_SLOT,
            platform = GamePlatform.N3DS
        )
    }

    private fun parseSaveStateName(fileName: String): ParsedSaveStateName? {
        val match = SAVE_STATE_FILE_REGEX.matchEntire(fileName) ?: return null
        return ParsedSaveStateName(
            serial = match.groupValues[1].normalizeSerialKey() ?: return null,
            crc = null,
            slot = match.groupValues[2].toIntOrNull() ?: return null
        )
    }

    private fun isPrimarySaveState(fileName: String): Boolean {
        return fileName.endsWith(".cst", ignoreCase = true) &&
            !fileName.endsWith(".backup", ignoreCase = true) &&
            !fileName.contains(".resume.", ignoreCase = true)
    }

    private fun String?.normalizeSerialKey(): String? {
        return normalizeSaveStateSerialKey()
    }

    private fun normalizeTitleKey(value: String?): String? {
        return value
            ?.trim()
            ?.lowercase(Locale.ROOT)
            ?.replace(Regex("[^\\p{L}\\p{N}]+"), " ")
            ?.replace(Regex("\\s+"), " ")
            ?.trim()
            ?.takeIf { it.isNotBlank() }
    }

    private fun isUsableTitle(value: String?): Boolean {
        if (value.isNullOrBlank()) return false
        val trimmed = value.trim()
        return !trimmed.startsWith("content://") &&
            !trimmed.startsWith("primary%3A", ignoreCase = true) &&
            !trimmed.contains("%2F", ignoreCase = true) &&
            !trimmed.contains("%3A", ignoreCase = true)
    }

    private data class ParsedSaveStateName(
        val serial: String,
        val crc: String?,
        val slot: Int
    )

    private data class FallbackGameInfo(
        val serial: String?,
        val title: String,
        val coverArtPath: String?
    )

    private data class LibraryIndex(
        val bySerial: Map<String, GameItem>,
        val byTitle: Map<String, List<GameItem>>,
        val byPath: Map<String, GameItem>,
        val allGames: List<GameItem>
    ) {
        fun findBestMatch(serial: String?, titleHint: String?, platform: GamePlatform? = null): GameItem? {
            serial?.let { bySerial[it] }?.takeIf { platform == null || it.platform == platform }?.let { return it }
            val titleKey = titleHint
                ?.trim()
                ?.lowercase(Locale.ROOT)
                ?.replace(Regex("[^\\p{L}\\p{N}]+"), " ")
                ?.replace(Regex("\\s+"), " ")
                ?.trim()
            return titleKey?.let { byTitle[it]?.filter { game -> platform == null || game.platform == platform }?.singleOrNull() }
        }
    }

}

private fun String.sha1(): String {
    val digest = MessageDigest.getInstance("SHA-1")
    return digest.digest(toByteArray()).joinToString("") { "%02x".format(it) }
}

private fun readCoreSaveStateHeader(input: InputStream): Int? {
    val bytes = ByteArray(SAVE_STATE_HEADER_BYTES)
    var offset = 0
    while (offset < bytes.size) {
        val read = input.read(bytes, offset, bytes.size - offset)
        if (read <= 0) return null
        offset += read
    }
    if (!bytes.copyOfRange(0, SAVE_STATE_HEADER_MAGIC.size).contentEquals(SAVE_STATE_HEADER_MAGIC)) {
        return null
    }
    return SAVE_STATE_HEADER_MAGIC.size
}

private fun InputStream.copyBoundedTo(output: java.io.OutputStream, maxBytes: Long): Long {
    val buffer = ByteArray(DEFAULT_BUFFER_SIZE)
    var total = 0L
    while (true) {
        val read = read(buffer)
        if (read < 0) break
        total += read
        require(total <= maxBytes) { "Selected save-state file is too large" }
        output.write(buffer, 0, read)
    }
    return total
}
