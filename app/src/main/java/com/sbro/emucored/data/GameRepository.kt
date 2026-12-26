// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.data

import android.content.Context
import android.net.Uri
import android.provider.DocumentsContract
import android.util.Log
import androidx.core.net.toUri
import androidx.documentfile.provider.DocumentFile
import com.sbro.emucored.core.ArchiveGameIdentity
import com.sbro.emucored.core.ConsoleImageAccess
import com.sbro.emucored.core.GameZipArchive
import com.sbro.emucored.core.DiscHeader
import com.sbro.emucored.core.DiscHeaderReader
import com.sbro.emucored.core.DocumentPathResolver
import com.sbro.emucored.core.EmulatorBridge
import com.sbro.emucored.core.PlatformUiCapabilities
import com.sbro.emucored.core.SetupValidator
import com.sbro.emucored.core.N3dsGameFormats
import com.sbro.emucored.core.wiiu.WiiUGameMetadataReader
import com.sbro.emucored.core.wiiu.WiiUTitleFolder
import com.sbro.emucored.core.N3dsGameMetadataReader
import com.sbro.emucored.data.covers.CoverIndexRepository
import java.io.File

data class GameItem(
    val title: String,
    val path: String,
    val fileName: String,
    val fileSize: Long,
    val lastModified: Long,
    val coverArtPath: String? = null,
    val serial: String? = null,
    val platform: GamePlatform = GamePlatform.N3DS,
    /** GameCube/Wii six-character game ID read from the disc header; independent of the file name. */
    val discId: String? = null,
    /** Internal disc name from the header, used when the file name is shortened or abbreviated. */
    val discName: String? = null
) {
    /** Keep explicit region/revision evidence for artwork while the UI title stays clean. */
    val coverLookupTitles: List<String> get() = resolveCoverLookupTitles(platform, title, fileName, discId, discName)
    val coverLookupTitle: String get() = coverLookupTitles.firstOrNull().orEmpty()

    companion object {
        /**
         * DS header titles are short ROM names ("S.MARIO64DS"), so try the
         * filename first. 3DS SMDH titles are preferred, with the filename as a
         * fallback for truncated cartridge metadata ("Mario & Luigi").
         */
        fun resolveCoverLookupTitles(
            platform: GamePlatform,
            title: String,
            fileName: String,
            discId: String? = null,
            discName: String? = null
        ): List<String> {
            val ordered = when (platform) {
                GamePlatform.NDS -> listOf(fileName, title)
                GamePlatform.N3DS -> listOf(title, fileName)
                // The file name stays first because it is the cover cache key; the disc ID is
                // matched before any name and the internal name catches abbreviated files.
                GamePlatform.GAMECUBE, GamePlatform.WII -> listOf(fileName, title) +
                    listOfNotNull(discId?.takeIf(String::isNotBlank)?.let { CoverIndexRepository.discIdHint(it) }, discName)
                else -> listOf(fileName, title)
            }
            return ordered.map(String::trim).filter(String::isNotBlank).distinct()
        }
    }
}

class GameRepository {

    companion object {
        private const val TAG = "GameRepository"
        // Keep the library honest with what the bundled ECD core mounts.
        private val COVER_EXTENSIONS = setOf("jpg", "jpeg", "png", "webp")
        private val COVER_DIRECTORY_NAMES = setOf("covers", "cover", "art", "artwork", "boxart", "box art")
        private const val MAX_DOCUMENT_SCAN_DEPTH = 32
        private const val MAX_DOCUMENT_SCAN_ENTRIES = 20_000
        internal fun libraryIdentity(path: String): String {
            if (!path.startsWith("content://")) {
                return runCatching { File(path).canonicalPath }
                    .getOrDefault(File(path).absolutePath)
            }
            return runCatching {
                val uri = path.toUri()
                val documentId = DocumentsContract.getDocumentId(uri)
                "${uri.authority}:$documentId"
            }.getOrDefault(path)
        }

        internal fun parentDocumentId(documentId: String): String? {
            val separatorIndex = documentId.lastIndexOf('/')
            if (separatorIndex >= 0) return documentId.substring(0, separatorIndex)

            val volumeSeparatorIndex = documentId.indexOf(':')
            return if (volumeSeparatorIndex >= 0 && volumeSeparatorIndex < documentId.lastIndex) {
                documentId.substring(0, volumeSeparatorIndex + 1)
            } else {
                null
            }
        }

        internal fun relativeDocumentSegments(rootDocumentId: String, targetDocumentId: String): List<String>? {
            if (targetDocumentId == rootDocumentId) return emptyList()
            val prefix = if (rootDocumentId.endsWith(':')) rootDocumentId else "$rootDocumentId/"
            if (!targetDocumentId.startsWith(prefix)) return null
            return targetDocumentId.removePrefix(prefix).split('/').filter(String::isNotBlank)
        }
    }

    fun scanDirectory(path: String, context: Context): List<GameItem> {
        return scanDirectory(path, context, emptyMap())
    }

    fun scanDirectory(
        path: String,
        context: Context,
        cachedGamesByPath: Map<String, GameItem>,
        shouldAbort: () -> Boolean = { false },
        preferEnglishTitles: Boolean = false
    ): List<GameItem> {
        val dir = File(path)
        if (!dir.exists() || !dir.isDirectory) return emptyList()
        return try {
            scanLocalDirectory(
                dir,
                context,
                cachedGamesByPath,
                shouldAbort,
                preferEnglishTitles
            ).sortedBy { it.title.lowercase() }
        } finally {
            WiiUGameMetadataReader.close()
        }
    }

    fun scanDirectoryFromUri(uri: Uri, context: Context): List<GameItem> {
        return scanDirectoryFromUri(uri, context, emptyMap())
    }

    fun scanDirectoryFromUri(
        uri: Uri,
        context: Context,
        cachedGamesByPath: Map<String, GameItem>,
        shouldAbort: () -> Boolean = { false },
        preferEnglishTitles: Boolean = false
    ): List<GameItem> {
        if (!DocumentsContract.isTreeUri(uri)) {
            return emptyList()
        }
        return runCatching {
            val docFile = DocumentFile.fromTreeUri(context, uri) ?: return@runCatching emptyList()
            scanDocumentFile(
                docFile,
                context,
                cachedGamesByPath,
                shouldAbort,
                preferEnglishTitles = preferEnglishTitles,
                depth = 0,
                budget = DocumentScanBudget()
            )
                .sortedBy { it.title.lowercase() }
        }.also { WiiUGameMetadataReader.close() }.onFailure { error ->
            if (error is kotlinx.coroutines.CancellationException) throw error
            Log.w(TAG, "Unable to scan document tree: $uri", error)
        }.getOrDefault(emptyList())
    }

    fun findCoverForGame(
        path: String,
        context: Context,
        serial: String? = null,
        title: String? = null
    ): String? {
        val platform = PlatformUiCapabilities.forGame(path).platform
        val displayName = DocumentPathResolver.getDisplayName(context, path)
        val lookupTitles = GameItem.resolveCoverLookupTitles(platform, title.orEmpty(), displayName)
        val lookupTitle = lookupTitles.firstOrNull().orEmpty()
        val candidate = if (path.startsWith("content://")) {
            runCatching { findDocumentCover(path, context, serial, lookupTitle, platform) }
                .onFailure { error -> Log.w(TAG, "Unable to find cover for document URI: $path", error) }
                .getOrNull()
        } else {
            findLocalCover(path, context, serial, lookupTitle, platform)
        }
        return CoverArtRepository(context).displayCoverPath(
            serial, lookupTitle, candidate, platform, lookupTitles.drop(1)
        )
    }

    fun downloadCoverForGame(game: GameItem, context: Context): String? {
        CustomGameCoverRepository(context).findCustomCoverPath(game.path)?.let { return it }
        // A loose homebrew ELF has no retail identity; do not guess its artwork from a short filename.
        val serial = game.serial?.takeIf(String::isNotBlank)
        val platform = PlatformUiCapabilities.forGame(game.path, game.platform).platform
        val covers = CoverArtRepository(context)
        val lookupTitles = game.coverLookupTitles
        val lookupTitle = lookupTitles.firstOrNull()
        val downloaded = covers.downloadCover(
            serial,
            title = lookupTitle,
            platform = platform,
            titleFallbacks = lookupTitles.drop(1)
        )
        if (covers.hasIndexedCover(serial, lookupTitle, platform, lookupTitles.drop(1))) return downloaded
        return downloaded
            ?: game.coverArtPath?.takeIf { File(it).isFile && !covers.isEmbeddedIconPath(it) }
            ?: if (platform == GamePlatform.N3DS && usesEmbeddedIcon(game.fileName)) {
                N3dsGameMetadataReader.extractIcon(context, game.path)
            } else {
                null
            }
    }

    private fun usesEmbeddedIcon(fileName: String): Boolean {
        val extension = fileName.substringAfterLast('.', "")
        return N3dsGameFormats.homebrewFormats.any { it.equals(extension, ignoreCase = true) }
    }

    private fun scanLocalDirectory(
        dir: File,
        context: Context,
        cachedGamesByPath: Map<String, GameItem>,
        shouldAbort: () -> Boolean,
        preferEnglishTitles: Boolean = false,
        wiiUFolder: String? = null
    ): List<GameItem> {
        val items = mutableListOf<GameItem>()
        val children = dir.listFiles().orEmpty()
        val isWiiUTitle = WiiUTitleFolder.isOne(children.map(File::getName))
        val coverCandidates = buildLocalCoverCandidates(children)
        val coverRepository = CoverArtRepository(context)
        val customCoverRepository = CustomGameCoverRepository(context)

        children.forEach { file ->
            if (shouldAbort()) return items
            // The rest of a Wii U game's folder is its own data, whatever the files there are called.
            if (isWiiUTitle && !file.name.equals(WiiUTitleFolder.CODE, true)) return@forEach
            if (wiiUFolder != null && !WiiUTitleFolder.isProgram(file.name)) return@forEach
            if (file.extension.equals("tmd", true) && !(WiiUTitleFolder.isPackage(file.name) &&
                    isWiiUGamePackage(context, file.absolutePath))) return@forEach
            val packageFolder = dir.name.takeIf { WiiUTitleFolder.isPackage(file.name) }
            val name = WiiUTitleFolder.libraryName(wiiUFolder ?: packageFolder, file.name)
            when {
                file.isDirectory && normalizeBaseName(file.name) !in COVER_DIRECTORY_NAMES -> {
                    items.addAll(
                        scanLocalDirectory(
                            file,
                            context,
                            cachedGamesByPath,
                            shouldAbort,
                            preferEnglishTitles,
                            wiiUFolder = dir.name.takeIf { isWiiUTitle }
                        )
                    )
                }

                file.isFile && file.extension.equals("zip", ignoreCase = true) -> {
                    items.addAll(scanArchiveGames(context, file.absolutePath, file.length(),
                        file.lastModified(), cachedGamesByPath, shouldAbort))
                }
                file.isFile && GamePlatform.isSupportedName(file.name) -> {
                    val platform = com.sbro.emucored.core.ConsoleGameDiscovery.identify(context, file.absolutePath, file.name,
                        checkActive = { if (shouldAbort()) throw kotlinx.coroutines.CancellationException("Library scan cancelled") }) ?: return@forEach
                    if (platform == GamePlatform.N3DS && file.extension.equals("zip", true) && N3dsGameMetadataReader.read(context, file.absolutePath) == null) return@forEach
                    val entrySize = file.length()
                    val cachedGame = cachedGamesByPath[file.absolutePath]
                    val canReuseCachedMetadata = cachedGame != null &&
                        cachedGame.platform == platform &&
                        cachedGame.fileSize == entrySize &&
                        cachedGame.lastModified == file.lastModified() &&
                        cachedGame.fileName == name && !cachedGame.mayLackKey()
                    val metadata = if (canReuseCachedMetadata) {
                        com.sbro.emucored.core.GameMetadata(cachedGame.title, cachedGame.serial)
                    } else {
                        val sourcePath = file.absolutePath
                        val sourceMetadata = EmulatorBridge.getGameMetadata(
                            sourcePath,
                            readDiscMetadata = platform == GamePlatform.NDS
                        )
                        val (containerTitle, containerSerial) = readContainerMetadata(
                            platform, context, sourcePath
                        )
                        sourceMetadata.copy(
                            title = containerTitle ?: wiiUFolder ?: packageFolder ?: sourceMetadata.title,
                            serial = containerSerial ?: sourceMetadata.serial
                        )
                    }
                    val cleanTitle = EmulatorBridge.cleanGameDisplayTitle(metadata.title, name)
                    val serial = metadata.serial
                    if (platform == GamePlatform.WIIU && WiiUGameMetadataReader.isAddOn(serial)) return@forEach
                    val title = cleanTitle
                    val disc = discHeaderFor(context, platform, file.absolutePath, cachedGame, canReuseCachedMetadata)
                    val coverLookupTitles = GameItem.resolveCoverLookupTitles(
                        platform, title, name, disc?.gameId, disc?.internalName
                    )
                    val coverLookupTitle = coverLookupTitles.firstOrNull().orEmpty()
                    items += GameItem(
                        title = title,
                        path = file.absolutePath,
                        fileName = name,
                        fileSize = entrySize,
                        lastModified = file.lastModified(),
                        coverArtPath = if (platform != GamePlatform.N3DS) {
                            customCoverRepository.findCustomCoverPath(file.absolutePath)
                                ?: coverRepository.findCachedCoverPath(
                                    serial,
                                    title = coverLookupTitle,
                                    platform = platform
                                )
                                ?: wiiUIcon(context, coverRepository, platform, file.absolutePath, serial, coverLookupTitles)
                                ?: cachedGame?.coverArtPath?.takeIf { File(it).exists() }
                                ?: coverCandidates[normalizeBaseName(file.nameWithoutExtension)]?.absolutePath
                                ?: coverCandidates[normalizeBaseName(cleanGameName(title))]?.absolutePath
                        } else {
                            customCoverRepository.findCustomCoverPath(file.absolutePath)
                                ?: coverRepository.findCachedCoverPath(serial, title = coverLookupTitle)
                                ?: (if (!coverRepository.hasIndexedCover(serial, coverLookupTitle, platform, coverLookupTitles.drop(1)) && usesEmbeddedIcon(file.name)) {
                                    N3dsGameMetadataReader.extractIcon(context, file.absolutePath)
                                } else {
                                    null
                                })
                                ?: cachedGame?.coverArtPath?.takeIf {
                                    File(it).exists() && !coverRepository.isEmbeddedIconPath(it)
                                }
                                ?: coverCandidates[normalizeBaseName(file.nameWithoutExtension)]?.absolutePath
                                ?: coverCandidates[normalizeBaseName(cleanGameName(title))]?.absolutePath
                        },
                        serial = serial,
                        platform = platform,
                        discId = disc?.gameId,
                        discName = disc?.internalName
                    )
                }
            }
        }

        return items
    }

    private fun scanDocumentFile(
        docFile: DocumentFile,
        context: Context,
        cachedGamesByPath: Map<String, GameItem>,
        shouldAbort: () -> Boolean,
        preferEnglishTitles: Boolean = false,
        depth: Int,
        budget: DocumentScanBudget,
        wiiUFolder: String? = null
    ): List<GameItem> {
        if (depth > MAX_DOCUMENT_SCAN_DEPTH || !budget.tryEnterDirectory(docFile.uri.toString())) {
            return emptyList()
        }
        val items = mutableListOf<GameItem>()
        val children = runCatching { docFile.listFiles() }.getOrDefault(emptyArray())
        // Already-authorized parent evidence is both exact and independent of
        // the number of sibling folders elsewhere in a user's library tree.
        val siblingDocuments by lazy { children.map { child ->
            if (shouldAbort()) throw kotlinx.coroutines.CancellationException("Library scan cancelled")
            documentDisplayName(context, child) to child.uri.toString()
        } }
        val isWiiUTitle = WiiUTitleFolder.isOne(children.map { documentDisplayName(context, it) })
        val coverCandidates = buildDocumentCoverCandidates(children)
        val coverRepository = CoverArtRepository(context)
        val customCoverRepository = CustomGameCoverRepository(context)

        for (file in children) {
            if (shouldAbort() || !budget.tryVisitEntry()) return items
            val mimeType = runCatching { file.type }.getOrNull()
            val storedName = documentDisplayName(context, file)
            if (isWiiUTitle && !storedName.equals(WiiUTitleFolder.CODE, true)) continue
            if (wiiUFolder != null && !WiiUTitleFolder.isProgram(storedName)) continue
            if (storedName.endsWith(".tmd", ignoreCase = true) && !(WiiUTitleFolder.isPackage(storedName) &&
                    isWiiUGamePackage(context, file.uri.toString()))) continue
            val packageFolder = if (WiiUTitleFolder.isPackage(storedName)) documentDisplayName(context, docFile) else null
            val name = WiiUTitleFolder.libraryName(wiiUFolder ?: packageFolder, storedName)
            when (SetupValidator.classifyDocumentEntry(mimeType, name)) {
                SetupValidator.DocumentEntryKind.DIRECTORY,
                SetupValidator.DocumentEntryKind.UNKNOWN -> {
                    if (normalizeBaseName(name) !in COVER_DIRECTORY_NAMES) {
                        items.addAll(
                            scanDocumentFile(
                                file,
                                context,
                                cachedGamesByPath,
                                shouldAbort,
                                preferEnglishTitles,
                                depth + 1,
                                budget,
                                wiiUFolder = documentDisplayName(context, docFile).takeIf { isWiiUTitle }
                            )
                        )
                    }
                }
                SetupValidator.DocumentEntryKind.GAME_FILE -> {
                    if (name.endsWith(".zip", ignoreCase = true)) {
                        items.addAll(scanArchiveGames(context, file.uri.toString(),
                            runCatching { file.length() }.getOrDefault(0L),
                            runCatching { file.lastModified() }.getOrDefault(0L), cachedGamesByPath, shouldAbort))
                        continue
                    }
                    val uriPath = file.uri.toString()
                    com.sbro.emucored.core.ConsoleImageAccess.rememberDocumentParent(context, uriPath, docFile.uri.toString(), name)
                    val platform = com.sbro.emucored.core.ConsoleGameDiscovery.identify(context, uriPath, name,
                        siblingDocuments = if (com.sbro.emucored.core.ConsoleImageParts.isMultipart(name)) siblingDocuments else null,
                        checkActive = { if (shouldAbort()) throw kotlinx.coroutines.CancellationException("Library scan cancelled") }) ?: continue
                    val fileSize = runCatching { file.length() }.getOrDefault(0L)
                    if (platform == GamePlatform.N3DS && name.endsWith(".zip", true) && N3dsGameMetadataReader.read(context, uriPath) == null) continue
                    val entrySize = fileSize
                    val lastModified = runCatching { file.lastModified() }.getOrDefault(0L)

                    val cachedGame = cachedGamesByPath[uriPath]
                    val canReuseCachedMetadata = cachedGame != null &&
                        cachedGame.platform == platform &&
                        cachedGame.fileSize == entrySize &&
                        cachedGame.lastModified == lastModified &&
                        cachedGame.fileName == name && !cachedGame.mayLackKey()
                    val metadata = if (canReuseCachedMetadata) {
                        com.sbro.emucored.core.GameMetadata(cachedGame.title, cachedGame.serial)
                    } else {
                        val sourcePath = uriPath
                        val sourceMetadata = EmulatorBridge.getGameMetadata(
                            sourcePath,
                            readDiscMetadata = platform == GamePlatform.NDS
                        )
                        val (containerTitle, containerSerial) = readContainerMetadata(
                            platform, context, sourcePath
                        )
                        sourceMetadata.copy(
                            title = containerTitle ?: wiiUFolder ?: packageFolder ?: sourceMetadata.title,
                            serial = containerSerial ?: sourceMetadata.serial
                        )
                    }

                    val cleanTitle = cleanScannedTitle(metadata.title, name)
                    val serial = metadata.serial
                    if (platform == GamePlatform.WIIU && WiiUGameMetadataReader.isAddOn(serial)) continue
                    val title = cleanTitle
                    val disc = discHeaderFor(context, platform, uriPath, cachedGame, canReuseCachedMetadata)
                    val coverLookupTitles = GameItem.resolveCoverLookupTitles(
                        platform, title, name, disc?.gameId, disc?.internalName
                    )
                    val coverLookupTitle = coverLookupTitles.firstOrNull().orEmpty()
                    items += GameItem(
                        title = title,
                        path = uriPath,
                        fileName = name,
                        fileSize = entrySize,
                        lastModified = lastModified,
                        coverArtPath = if (platform != GamePlatform.N3DS) {
                            customCoverRepository.findCustomCoverPath(uriPath)
                                ?: coverRepository.findCachedCoverUri(
                                    serial,
                                    title = coverLookupTitle,
                                    platform = platform
                                )
                                ?: wiiUIcon(context, coverRepository, platform, uriPath, serial, coverLookupTitles)
                                ?: cachedGame?.coverArtPath
                                ?: coverCandidates[normalizeBaseName(name.substringBeforeLast('.'))]?.uri?.toString()
                                ?: coverCandidates[normalizeBaseName(cleanGameName(title))]?.uri?.toString()
                        } else {
                            customCoverRepository.findCustomCoverPath(uriPath)
                                ?: coverRepository.findCachedCoverUri(serial, title = coverLookupTitle)
                                ?: (if (!coverRepository.hasIndexedCover(serial, coverLookupTitle, platform, coverLookupTitles.drop(1)) && usesEmbeddedIcon(name)) {
                                    N3dsGameMetadataReader.extractIcon(context, uriPath)
                                } else {
                                    null
                                })
                                ?: cachedGame?.coverArtPath?.takeIf {
                                    !coverRepository.isEmbeddedIconPath(it)
                                }
                                ?: coverCandidates[normalizeBaseName(name.substringBeforeLast('.'))]?.uri?.toString()
                                ?: coverCandidates[normalizeBaseName(cleanGameName(title))]?.uri?.toString()
                        },
                        serial = serial,
                        platform = platform,
                        discId = disc?.gameId,
                        discName = disc?.internalName
                    )
                }
                SetupValidator.DocumentEntryKind.OTHER -> Unit
            }
        }

        return items
    }

    /** A ZIP may contain several games; each keeps a separate stable identity and save namespace. */
    private fun scanArchiveGames(
        context: Context, source: String, sourceSize: Long, lastModified: Long,
        cachedGamesByPath: Map<String, GameItem>, shouldAbort: () -> Boolean
    ): List<GameItem> {
        fun checkActive() {
            if (shouldAbort()) throw kotlinx.coroutines.CancellationException("Library scan cancelled")
        }
        return runCatching {
            checkActive()
            val archive = ConsoleImageAccess.prepareArchiveForProbe(context, source, checkActive = ::checkActive)
                ?: return@runCatching emptyList()
            archive.use {
                val names = GameZipArchive.entries(File(it.path), ::checkActive) { name ->
                    GamePlatform.isSupportedArchiveEntry(name)
                }
                val covers = CoverArtRepository(context)
                val custom = CustomGameCoverRepository(context)
                names.mapNotNull { name ->
                    checkActive()
                    val identity = runCatching { ArchiveGameIdentity(source, name).encode() }.getOrNull()
                        ?: return@mapNotNull null
                    val platform = GamePlatform.forPath(identity) ?: return@mapNotNull null
                    val displayName = name.substringAfterLast('/')
                    val title = EmulatorBridge.cleanGameDisplayTitle(displayName.substringBeforeLast('.'), displayName)
                    val cached = cachedGamesByPath[identity]
                    // Read under the same key downloadCoverForGame writes (coverLookupTitles),
                    // not the cleaned display title, or archived games never hit their cover.
                    val lookupTitle = GameItem.resolveCoverLookupTitles(platform, title, displayName).firstOrNull()
                    val cover = custom.findCustomCoverPath(identity)
                        ?: covers.findCachedCoverPath(null, title = lookupTitle, platform = platform)
                        ?: cached?.coverArtPath
                    GamePlatform.remember(identity, platform)
                    GameItem(title, identity, displayName, sourceSize, lastModified, cover, platform = platform)
                }
            }
        }.getOrElse { error ->
            if (error is kotlinx.coroutines.CancellationException) throw error
            Log.w(TAG, "Unable to scan game archive: $source", error)
            emptyList()
        }
    }
    /** The disc header names the game even when the file does not; cached until the file changes. */
    private fun discHeaderFor(
        context: Context,
        platform: GamePlatform,
        path: String,
        cachedGame: GameItem?,
        cacheIsCurrent: Boolean
    ): DiscHeader? {
        if (platform != GamePlatform.GAMECUBE && platform != GamePlatform.WII) return null
        if (cacheIsCurrent && cachedGame?.discId != null) {
            return DiscHeader(cachedGame.discId, 0, cachedGame.discName.orEmpty())
        }
        return DiscHeaderReader.read(context, path)
    }

    /** The icon inside the game, only when no box art is known for it. */
    private fun wiiUIcon(
        context: Context, covers: CoverArtRepository, platform: GamePlatform, path: String, serial: String?, titles: List<String>
    ): String? = if (platform != GamePlatform.WIIU ||
        covers.hasIndexedCover(serial, titles.firstOrNull().orEmpty(), platform, titles.drop(1))) null
    else WiiUGameMetadataReader.icon(context, path)

    private fun isWiiUGamePackage(context: Context, path: String): Boolean = runCatching {
        val stream = if (path.startsWith("content://")) context.contentResolver.openInputStream(path.toUri()) else File(path).inputStream()
        stream?.use { input ->
            val start = ByteArray(WiiUTitleFolder.PACKAGE_START)
            var size = 0
            while (size < start.size) {
                val count = input.read(start, size, start.size - size)
                if (count <= 0) break
                size += count
            }
            WiiUTitleFolder.isGamePackage(start.copyOf(size))
        } == true
    }.getOrDefault(false)

    /** An encrypted game scanned before its key was added knows only its file name; it is read again. */
    private fun GameItem.mayLackKey(): Boolean = when (platform) {
        GamePlatform.WIIU -> serial == null && fileName.substringAfterLast('.', "").lowercase() in setOf("wud", "wux", "tmd")
        GamePlatform.N3DS -> title == EmulatorBridge.cleanGameDisplayTitle(null, fileName)
        else -> false
    }

    private fun readContainerMetadata(
        platform: GamePlatform,
        context: Context,
        path: String
    ): Pair<String?, String?> = when (platform) {
        GamePlatform.N3DS -> N3dsGameMetadataReader.read(context, path)
            ?.let { it.title to it.serial } ?: (null to null)
        GamePlatform.WIIU -> WiiUGameMetadataReader.read(context, path)?.let { it.title to it.serial } ?: (null to null)
        GamePlatform.NDS -> com.sbro.emucored.core.NdsGameMetadataReader.read(context, path)
            ?.let { it.title to it.serial } ?: (null to null)
        else -> null to null
    }

    private fun findLocalCover(
        path: String,
        context: Context,
        serial: String?,
        title: String?,
        platform: GamePlatform = GamePlatform.N3DS
    ): String? {
        val file = File(path)
        val parent = file.parentFile ?: return null
        val baseName = normalizeBaseName(file.nameWithoutExtension)
        val titleKey = normalizeBaseName(cleanGameName(title ?: EmulatorBridge.getGameTitle(path)))
        val coverCandidates = buildLocalCoverCandidates(parent.listFiles().orEmpty())
        val coverRepo = CoverArtRepository(context)
        return CustomGameCoverRepository(context).findCustomCoverPath(path)
            ?: coverRepo.findCachedCoverPath(serial, title = title, platform = platform)
            ?: (if (platform == GamePlatform.N3DS && !coverRepo.hasIndexedCover(serial, title, platform) &&
                usesEmbeddedIcon(file.name)) {
                N3dsGameMetadataReader.extractIcon(context, path)
            } else {
                null
            })
            ?: coverCandidates[baseName]?.absolutePath
            ?: coverCandidates[titleKey]?.absolutePath
    }

    private fun findDocumentCover(
        path: String,
        context: Context,
        serial: String?,
        title: String?,
        platform: GamePlatform = GamePlatform.N3DS
    ): String? {
        val coverRepo = CoverArtRepository(context)
        CustomGameCoverRepository(context).findCustomCoverPath(path)?.let { return it }
        coverRepo.findCachedCoverUri(serial, title = title, platform = platform)?.let { return it }
        val uri = path.toUri()
        val document = DocumentFile.fromSingleUri(context, uri) ?: return null
        if (platform == GamePlatform.N3DS && !coverRepo.hasIndexedCover(serial, title, platform) &&
            usesEmbeddedIcon(document.name.orEmpty())) {
            N3dsGameMetadataReader.extractIcon(context, path)?.let { return it }
        }
        val parent = findDocumentParent(context, uri) ?: return null
        val baseName = normalizeBaseName(document.name.orEmpty().substringBeforeLast('.'))
        val titleKey = normalizeBaseName(cleanGameName(title ?: document.name.orEmpty().substringBeforeLast('.')))
        val coverCandidates = buildDocumentCoverCandidates(parent.listFiles())
        return coverCandidates[baseName]?.uri?.toString()
            ?: coverCandidates[titleKey]?.uri?.toString()
    }

    private fun findDocumentParent(context: Context, documentUri: Uri): DocumentFile? {
        val documentId = DocumentsContract.getDocumentId(documentUri)
        val parentId = parentDocumentId(documentId) ?: return null
        val persistedTrees = context.contentResolver.persistedUriPermissions
            .asSequence()
            .filter { permission -> permission.isReadPermission && permission.uri.authority == documentUri.authority }
            .mapNotNull { permission ->
                val rootId = runCatching { DocumentsContract.getTreeDocumentId(permission.uri) }.getOrNull()
                    ?: return@mapNotNull null
                Triple(permission.uri, rootId, relativeDocumentSegments(rootId, parentId))
            }
            .filter { (_, _, segments) -> segments != null }
            .sortedByDescending { (_, rootId, _) -> rootId.length }
            .toList()

        for ((treeUri, _, nullableSegments) in persistedTrees) {
            var current = DocumentFile.fromTreeUri(context, treeUri) ?: continue
            var found = true
            for (segment in nullableSegments.orEmpty()) {
                current = current.findFile(segment) ?: run {
                    found = false
                    break
                }
            }
            if (found) return current
        }

        return null
    }

    private fun normalizeBaseName(value: String): String {
        return value.lowercase()
            .replace('_', ' ')
            .replace('-', ' ')
            .replace(Regex("""\[[^]]*]|\([^)]*\)"""), " ")
            .replace(Regex("""\b(disc|disk|cd|dvd)\s*[0-9]+\b"""), " ")
            .replace(Regex("""\b\(?(usa|eur|europe|japan|jpn|beta|demo|proto|prototype|rev\s*[a-z0-9]+)\)?\b"""), " ")
            .replace(Regex("\\s+"), " ")
            .trim()
    }

    private fun cleanGameName(value: String): String {
        return value.substringBeforeLast('.')
            .replace(Regex("""\s+"""), " ")
            .trim()
    }

    private fun cleanScannedTitle(rawTitle: String, displayName: String): String {
        return EmulatorBridge.cleanGameDisplayTitle(rawTitle, displayName)
    }

    private fun buildLocalCoverCandidates(children: Array<out File>): Map<String, File> {
        val directFiles = children.filter { it.isFile && it.extension.lowercase() in COVER_EXTENSIONS }
        val nestedCoverFiles = children
            .filter { it.isDirectory && normalizeBaseName(it.name) in COVER_DIRECTORY_NAMES }
            .flatMap { it.listFiles().orEmpty().asIterable() }
            .filter { it.isFile && it.extension.lowercase() in COVER_EXTENSIONS }

        return (directFiles + nestedCoverFiles).associateBy { normalizeBaseName(cleanGameName(it.nameWithoutExtension)) }
    }

    private fun buildDocumentCoverCandidates(
        children: Array<DocumentFile>
    ): Map<String, DocumentFile> {
        val directFiles = children
            .filter {
                runCatching { it.type }.getOrNull() != DocumentsContract.Document.MIME_TYPE_DIR &&
                    documentDisplayName(null, it)
                        .substringAfterLast('.', "")
                        .lowercase() in COVER_EXTENSIONS
            }
        val nestedCoverFiles = children
            .filter {
                val type = runCatching { it.type }.getOrNull()
                (type == DocumentsContract.Document.MIME_TYPE_DIR || type == null) &&
                    normalizeBaseName(documentDisplayName(null, it)) in COVER_DIRECTORY_NAMES
            }
            .flatMap { runCatching { it.listFiles().asIterable() }.getOrDefault(emptyList()) }
            .filter {
                runCatching { it.type }.getOrNull() != DocumentsContract.Document.MIME_TYPE_DIR &&
                    documentDisplayName(null, it)
                        .substringAfterLast('.', "")
                        .lowercase() in COVER_EXTENSIONS
            }

        return (directFiles + nestedCoverFiles).associateBy {
            normalizeBaseName(cleanGameName(documentDisplayName(null, it).substringBeforeLast('.')))
        }
    }

    private fun documentDisplayName(context: Context?, document: DocumentFile): String {
        val rawName = runCatching { document.name }.getOrNull().orEmpty()
        if (rawName.isNotBlank()) return DocumentPathResolver.normalizeDisplayName(rawName)
        if (context == null) return ""
        return runCatching { DocumentPathResolver.getDisplayName(context, document.uri.toString()) }
            .getOrDefault("")
    }

    private class DocumentScanBudget {
        private var visitedEntries = 0
        private val visitedDirectories = HashSet<String>()

        fun tryEnterDirectory(uri: String): Boolean = visitedDirectories.add(uri)

        fun tryVisitEntry(): Boolean {
            if (visitedEntries >= MAX_DOCUMENT_SCAN_ENTRIES) return false
            visitedEntries++
            return true
        }
    }
}
