// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.data

import android.content.Context
import android.graphics.BitmapFactory
import android.util.Log
import com.sbro.emucored.data.covers.CoverIndexRepository
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.util.Locale
import java.util.concurrent.CountDownLatch

data class CoverCacheClearResult(
    val deletedFiles: Int,
    val freedBytes: Long,
    val failedFiles: Int
) {
    val fullyCleared: Boolean
        get() = failedFiles == 0
}

class CoverArtRepository(context: Context) {

    companion object {
        private const val TAG = "CoverArtRepository"
        private const val CONNECT_TIMEOUT_MS = 8000
        private const val READ_TIMEOUT_MS = 12000
        private const val MISS_TTL_MS = 7L * 24L * 60L * 60L * 1000L // 7 days
        private const val TRANSIENT_MISS_TTL_MS = 6L * 60L * 60L * 1000L // 6 hours
        private val downloadFlightsLock = Any()
        private val downloadFlights = HashMap<String, PendingCoverDownload>()
    }

    private class PendingCoverDownload {
        val completed = CountDownLatch(1)
        @Volatile var result: String? = null
    }

    private val context = context.applicationContext

    private val coverCacheDirectory = CoverStorage.coverRoot(this.context)
    private val remoteImageCacheDirectory = CoverStorage.remoteImageRoot(this.context)
    private val legacyCacheRoots = CoverStorage.legacyRoots(this.context)

    private val darkTheme: Boolean by lazy {
        AppPreferences(context).getIsDarkThemeSync()
    }

    private val cacheDirectory by lazy {
        File(coverCacheDirectory, "emucored-n3ds-v2").apply {
            if (!exists() && mkdirs()) Log.d(TAG, "Cover cache directory created: $absolutePath")
        }
    }

    /** Clears only automatically downloaded covers. User-selected covers live in filesDir and are preserved. */
    fun clearCache(): CoverCacheClearResult = clearDirectories(listOf(coverCacheDirectory, legacyCacheRoots.first()))

    /** Clears all temporary cover/image downloads without touching library metadata or custom artwork. */
    fun clearAllTemporaryImageCaches(): CoverCacheClearResult =
        clearDirectories(listOf(coverCacheDirectory, remoteImageCacheDirectory) + legacyCacheRoots)


    fun isManagedCoverCachePath(path: String?): Boolean =
        CoverCachePolicy.isPathInside(path, coverCacheDirectory) ||
            legacyCacheRoots.any { CoverCachePolicy.isPathInside(path, it) }

    /** ROM-extracted SMDH icons are not box art; never present them as covers. */
    fun isEmbeddedIconPath(path: String?): Boolean =
        path?.contains("${File.separator}game-covers${File.separator}embedded-", ignoreCase = true) == true

    fun isCurrentCoverCachePath(path: String?): Boolean =
        CoverCachePolicy.isPathInside(path, cacheDirectory)

    fun isMissingManagedCover(path: String?): Boolean =
        isManagedCoverCachePath(path) && !path.isNullOrBlank() && !isUsableCoverFile(File(path))

    fun hasIndexedCover(
        serial: String?,
        title: String?,
        platform: GamePlatform = GamePlatform.N3DS,
        titleFallbacks: List<String> = emptyList()
    ): Boolean = CoverIndexRepository(context)
        .hasCover(serial, listOfNotNull(title) + titleFallbacks, platform)

    /** Never flash an embedded icon or a previous style before the selected artwork loads. */
    fun displayCoverPath(
        serial: String?,
        title: String?,
        candidate: String?,
        platform: GamePlatform = GamePlatform.N3DS,
        titleFallbacks: List<String> = emptyList()
    ): String? {
        val usableCandidate = candidate?.takeUnless(::isEmbeddedIconPath)
        if (usableCandidate != null && !isManagedCoverCachePath(usableCandidate)) return usableCandidate
        if (hasIndexedCover(serial, title, platform, titleFallbacks)) {
            return findCachedCoverPath(serial, title = title, platform = platform)
        }
        return usableCandidate
    }

    fun findCachedCoverPath(
        serial: String?,
        styleOverride: Int? = null,
        ignoreDisabled: Boolean = false,
        title: String? = null,
        platform: GamePlatform = GamePlatform.N3DS
    ): String? {
        val style = resolveCoverArtStyle(styleOverride)
        if (!ignoreDisabled && style == AppPreferences.COVER_ART_STYLE_DISABLED) {
            return null
        }
        // 3DS CIAs often expose a title but no serial, so the cache key falls
        // back to the game title in that case.
        val normalizedSerial = coverKey(serial, title, platform)
        if (normalizedSerial == null) {
            Log.d(TAG, "No serial or title provided")
            return null
        }
        val preferredFiles = if (style == AppPreferences.COVER_ART_STYLE_3D) {
            // Prefer the theme-matched variant, but a theme flip (system day/night) must not
            // make an already downloaded cover vanish offline or trigger a second download.
            val suffixes = if (darkTheme) listOf("_3d_dark", "_3d") else listOf("_3d", "_3d_dark")
            suffixes.flatMap { suffix ->
                listOf(
                    File(cacheDirectory, "$normalizedSerial$suffix.webp"),
                    File(cacheDirectory, "$normalizedSerial$suffix.png"),
                    File(cacheDirectory, "$normalizedSerial$suffix.jpg")
                )
            }
        } else {
            listOf(
                File(cacheDirectory, "$normalizedSerial.jpg"),
                File(cacheDirectory, "$normalizedSerial.png"),
                File(cacheDirectory, "$normalizedSerial.webp")
            )
        }
        preferredFiles.filter(File::exists).forEach { file ->
            if (!isUsableCoverFile(file)) {
                Log.w(TAG, "Removing invalid cached cover: ${file.absolutePath}")
                val _ = runCatching { file.delete() }
            }
        }
        val found = preferredFiles.firstOrNull(::isUsableCoverFile)
            ?: if (platform == GamePlatform.NDS && !serial.isNullOrBlank()) {
                // Old versions stored DS art without a platform prefix. Reuse it
                // only when the selected DS serial's indexed image proves its identity.
                val indexed = CoverIndexRepository(context).find(
                    serial, null, GamePlatform.NDS,
                    style == AppPreferences.COVER_ART_STYLE_3D, darkTheme
                )
                preferredFiles.firstNotNullOfOrNull { target ->
                    val legacy = File(cacheDirectory, target.name.removePrefix("nds_"))
                    if (indexed == null || !isUsableCoverFile(legacy) ||
                        !isVerifiedLegacyDsCover(legacy, serial, indexed.sha256)) null
                    else runCatching {
                        legacy.copyTo(target, overwrite = false)
                        target.takeIf(::isUsableCoverFile)
                    }.getOrElse { target.takeIf(::isUsableCoverFile) }
                }
            } else null
        Log.d(TAG, "Cached cover for $normalizedSerial (style=$style): ${if (found != null) "FOUND" else "NOT FOUND"}")
        return found?.absolutePath
    }

    fun findCachedCoverUri(
        serial: String?,
        styleOverride: Int? = null,
        ignoreDisabled: Boolean = false,
        title: String? = null,
        platform: GamePlatform = GamePlatform.N3DS
    ): String? {
        return findCachedCoverPath(serial, styleOverride, ignoreDisabled, title, platform)
    }

    fun downloadCover(
        serial: String?,
        styleOverride: Int? = null,
        ignoreDisabled: Boolean = false,
        title: String? = null,
        platform: GamePlatform = GamePlatform.N3DS,
        titleFallbacks: List<String> = emptyList()
    ): String? {
        val style = resolveCoverArtStyle(styleOverride)
        if (!ignoreDisabled && style == AppPreferences.COVER_ART_STYLE_DISABLED) {
            Log.d(TAG, "Cover download skipped: cover art style is disabled")
            return null
        }
        findCachedCoverPath(serial, style, ignoreDisabled, title, platform)?.let { return it }
        val coverKey = coverKey(serial, title, platform)
        if (coverKey == null) {
            Log.w(TAG, "Cannot download cover: no serial or title")
            return null
        }
        val coverBaseUrl = if (platform == GamePlatform.N3DS) resolveCoverBaseUrl(style) else null
        val flightKey = "$platform|$style|$darkTheme|$coverBaseUrl|$coverKey"
        lateinit var flight: PendingCoverDownload
        var ownsDownload = false
        synchronized(downloadFlightsLock) {
            flight = downloadFlights[flightKey] ?: PendingCoverDownload().also {
                downloadFlights[flightKey] = it
                ownsDownload = true
            }
        }
        if (!ownsDownload) {
            try {
                flight.completed.await()
            } catch (interrupted: InterruptedException) {
                Thread.currentThread().interrupt()
                return null
            }
            return flight.result
        }
        return try {
            downloadCoverResolved(serial, coverKey, style, coverBaseUrl, title, platform, titleFallbacks).also {
                flight.result = it
            }
        } finally {
            synchronized(downloadFlightsLock) {
                downloadFlights.remove(flightKey, flight)
            }
            flight.completed.countDown()
        }
    }

    private fun downloadCoverResolved(
        originalSerial: String?,
        normalizedSerial: String,
        style: Int,
        coverBaseUrl: String?,
        title: String?,
        platform: GamePlatform,
        titleFallbacks: List<String>
    ): String? {
        val targetExtension = if (style == AppPreferences.COVER_ART_STYLE_3D) "webp" else "jpg"

        Log.d(TAG, "========== COVER DOWNLOAD START ==========")
        Log.d(TAG, "Original serial: $originalSerial")
        Log.d(TAG, "Normalized serial: $normalizedSerial")
        Log.d(TAG, "Cover base URL: $coverBaseUrl")
        Log.d(TAG, "Cover style: $style")

        val coverFile = File(cacheDirectory, cacheFileName(normalizedSerial, style, targetExtension))
        if (isUsableCoverFile(coverFile)) {
            Log.d(TAG, "Cover already exists: ${coverFile.absolutePath}")
            Log.d(TAG, "========== COVER DOWNLOAD END (CACHED) ==========")
            return coverFile.absolutePath
        }
        if (coverFile.exists()) coverFile.delete()

        val missFile = File(cacheDirectory, cacheMissFileName(normalizedSerial, style))
        if (missFile.exists() && !isExpiredMiss(missFile)) {
            Log.d(TAG, "Recent miss marker found, skipping (age: ${System.currentTimeMillis() - missFile.lastModified()}ms)")
            Log.d(TAG, "========== COVER DOWNLOAD END (MISS CACHED) ==========")
            return null
        }

        var result: String? = null
        if (coverBaseUrl != null) {
            val extensionsToTry = if (style == AppPreferences.COVER_ART_STYLE_3D) listOf("webp", "png", "jpg") else listOf("jpg", "png", "webp")
            for (extension in extensionsToTry) {
                val targetFile = File(cacheDirectory, cacheFileName(normalizedSerial, style, extension))
                result = downloadFromUrl("$coverBaseUrl/$normalizedSerial.$extension", targetFile, missFile, "Custom")
                if (result != null) break
            }
        } else {
            val cover = CoverIndexRepository(context).find(
                originalSerial,
                listOfNotNull(title) + titleFallbacks,
                platform,
                style == AppPreferences.COVER_ART_STYLE_3D,
                darkTheme
            )
            if (cover != null) {
                result = downloadFromUrl(cover.url, coverFile, missFile, "IGDB catalog", cover.sha256)
            }
        }

        Log.d(TAG, "Download result: ${if (result != null) "SUCCESS" else "FAILED"}")
        Log.d(TAG, "========== COVER DOWNLOAD END ==========")
        return result
    }

    fun buildPublicCoverUrl(
        serial: String?,
        styleOverride: Int? = null,
        title: String? = null,
        platform: GamePlatform = GamePlatform.N3DS
    ): String? {
        val normalizedSerial = normalizeSerial(serial)
        val style = resolveCoverArtStyle(styleOverride)
        if (style == AppPreferences.COVER_ART_STYLE_DISABLED) return null
        val baseUrl = if (platform == GamePlatform.N3DS) resolveCoverBaseUrl(style) else null
        if (baseUrl != null && normalizedSerial != null) return "$baseUrl/$normalizedSerial.${if (style == AppPreferences.COVER_ART_STYLE_3D) "webp" else "jpg"}"
        return CoverIndexRepository(context).find(
            serial,
            title,
            platform,
            style == AppPreferences.COVER_ART_STYLE_3D,
            darkTheme
        )?.url
    }

    private fun downloadFromUrl(
        urlString: String,
        coverFile: File,
        missFile: File,
        sourceName: String,
        expectedSha256: String? = null
    ): String? {
        if (isUsableCoverFile(coverFile)) {
            return coverFile.absolutePath
        }
        if (coverFile.exists()) coverFile.delete()

        val connection = (URL(urlString).openConnection() as? HttpURLConnection)
            ?: run {
                Log.e(TAG, "$sourceName: Failed to create HTTP connection")
                return null
            }

        return try {
            connection.requestMethod = "GET"
            connection.instanceFollowRedirects = true
            connection.connectTimeout = CONNECT_TIMEOUT_MS
            connection.readTimeout = READ_TIMEOUT_MS
            connection.setRequestProperty("User-Agent", "Mozilla/5.0 (EmuCoreD)")
            connection.connect()

            val responseCode = connection.responseCode
            Log.d(TAG, "$sourceName: HTTP response code: $responseCode")

            if (responseCode != HttpURLConnection.HTTP_OK) {
                Log.w(TAG, "$sourceName: Cover not found (HTTP $responseCode)")
                recordMiss(missFile, permanent = responseCode == 404)
                return null
            }

            val contentLength = connection.contentLength
            Log.d(TAG, "$sourceName: Content length: $contentLength bytes")

            // Chunked HTTP responses legitimately report -1. Only an explicitly empty body is invalid.
            if (contentLength == 0 || contentLength > 16 * 1024 * 1024) {
                Log.w(TAG, "$sourceName: Invalid content length")
                recordMiss(missFile, permanent = false)
                return null
            }

            val tempFile = File.createTempFile("${coverFile.name}.", ".tmp", cacheDirectory)
            try {
                connection.inputStream.use { input ->
                    tempFile.outputStream().use { output ->
                        var copied = 0L
                        val buffer = ByteArray(8192)
                        while (true) {
                            val count = input.read(buffer)
                            if (count < 0) break
                            copied += count
                            require(copied <= 16 * 1024 * 1024) { "Cover exceeds size limit" }
                            output.write(buffer, 0, count)
                        }
                        Log.d(TAG, "$sourceName: Copied $copied bytes")
                    }
                }

                if (!expectedSha256.isNullOrBlank()) {
                    val digest = java.security.MessageDigest.getInstance("SHA-256")
                    tempFile.inputStream().use { input ->
                        val buffer = ByteArray(8192)
                        while (true) {
                            val count = input.read(buffer)
                            if (count < 0) break
                            digest.update(buffer, 0, count)
                        }
                    }
                    val actual = digest.digest().joinToString("") { "%02x".format(it) }
                    if (actual != expectedSha256) {
                        // Without a marker a stale index hash re-downloads the same file every sync.
                        recordMiss(missFile, permanent = false)
                        return null
                    }
                }
                if (!isUsableCoverFile(tempFile)) {
                    Log.w(TAG, "$sourceName: Downloaded file is not a valid image")
                    recordMiss(missFile, permanent = false)
                    return null
                }

                if (coverFile.exists()) coverFile.delete()
                if (!tempFile.renameTo(coverFile)) {
                    tempFile.copyTo(coverFile, overwrite = true)
                }
                if (!isUsableCoverFile(coverFile)) {
                    coverFile.delete()
                    return null
                }
                missFile.delete()

                Log.d(TAG, "$sourceName: SUCCESS - ${coverFile.absolutePath}")
                coverFile.absolutePath
            } finally {
                tempFile.delete()
            }
        } catch (e: Exception) {
            Log.e(TAG, "$sourceName: Error: ${e.message}", e)
            // No connectivity is not a miss: an offline start must not block downloads
            // for hours once the network is back.
            if (e !is java.io.IOException) recordMiss(missFile, permanent = false)
            null
        } finally {
            connection.disconnect()
        }
    }

    /**
     * Remembers failed lookups so the next library publish does not retry a
     * hopeless download every session. HTTP 404 stays cached for a week;
     * transient network failures only for a few hours.
     */
    private fun recordMiss(missFile: File, permanent: Boolean) {
        val _ = runCatching {
            missFile.parentFile?.mkdirs()
            missFile.writeText(
                (if (permanent) "404" else "transient") + " at ${System.currentTimeMillis()}"
            )
        }
    }

    private fun isExpiredMiss(missFile: File): Boolean {
        val age = System.currentTimeMillis() - missFile.lastModified()
        val permanent = runCatching { missFile.readText().startsWith("404") }.getOrDefault(false)
        return age >= if (permanent) MISS_TTL_MS else TRANSIENT_MISS_TTL_MS
    }

    private fun normalizeSerial(serial: String?): String? {
        if (serial.isNullOrBlank()) return null

        val regex = Regex("([A-Za-z]{4})[^a-zA-Z0-9]*([0-9]{3})[^a-zA-Z0-9]*([0-9]{2})")
        val altRegex = Regex("([A-Za-z]{4})[^a-zA-Z0-9]*([0-9]{5})")

        val cleanSerial = serial.trim().uppercase(Locale.ROOT)
        var formatted: String? = null

        val match = regex.find(cleanSerial)
        if (match != null) {
            formatted = "${match.groupValues[1]}-${match.groupValues[2]}${match.groupValues[3]}"
        } else {
            val altMatch = altRegex.find(cleanSerial)
            if (altMatch != null) {
                formatted = "${altMatch.groupValues[1]}-${altMatch.groupValues[2]}"
            }
        }

        return (formatted ?: cleanSerial.replace(Regex("[^A-Z0-9_-]"), ""))
            .also { Log.d(TAG, "Normalized: '$serial' -> '$it'") }
    }

    /** Cache key for a cover: the serial when available, otherwise the title. */
    private fun coverKey(serial: String?, title: String?, platform: GamePlatform): String? {
        val prefix = if (platform == GamePlatform.N3DS) "" else "${CoverIndexRepository.platformKey(platform)}_"
        normalizeSerial(serial)?.let { return prefix + it }
        val normalizedTitle = title?.trim()?.lowercase(Locale.ROOT)
            ?.takeIf { it.isNotBlank() }
            ?.let { java.security.MessageDigest.getInstance("SHA-256").digest(it.toByteArray(Charsets.UTF_8))
                .joinToString("") { byte -> "%02x".format(byte) } }
        return normalizedTitle?.takeIf { it.isNotBlank() }?.let { prefix + it }
    }

    private fun resolveCoverBaseUrl(style: Int = resolveCoverArtStyle()): String? {
        val preferences = AppPreferences(context)
        val configuredUrls = preferences.getCoverDownloadBaseUrlSync()
            ?.split(Regex("\\s+"))
            ?.map { it.trim().trimEnd('/') }
            ?.filter { it.isNotBlank() }
            .orEmpty()
        if (configuredUrls.isNotEmpty()) {
            return if (style == AppPreferences.COVER_ART_STYLE_3D) {
                configuredUrls.getOrNull(1) ?: configuredUrls.first()
            } else {
                configuredUrls.first()
            }
        }
        return null
    }

    private fun resolveCoverArtStyle(styleOverride: Int? = null): Int {
        return styleOverride ?: AppPreferences(context).getCoverArtStyleSync()
    }

    private fun cacheFileName(serial: String, style: Int, extension: String): String {
        return if (style == AppPreferences.COVER_ART_STYLE_3D) {
            "${serial}_3d${if (darkTheme) "_dark" else ""}.$extension"
        } else {
            "$serial.$extension"
        }
    }

    private fun cacheMissFileName(serial: String, style: Int): String {
        return if (style == AppPreferences.COVER_ART_STYLE_3D) {
            "${serial}_3d${if (darkTheme) "_dark" else ""}.miss"
        } else {
            "$serial.miss"
        }
    }

    private fun isUsableCoverFile(file: File): Boolean {
        if (!file.isFile || file.length() <= 0L) return false
        return runCatching {
            val options = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            BitmapFactory.decodeFile(file.absolutePath, options)
            options.outWidth > 0 && options.outHeight > 0
        }.getOrDefault(false)
    }

    private fun clearDirectories(directories: List<File>): CoverCacheClearResult {
        var deletedFiles = 0
        var freedBytes = 0L
        var failedFiles = 0

        directories.distinctBy { it.absolutePath }.forEach { directory ->
            if (!directory.exists()) return@forEach
            val root = runCatching { directory.canonicalFile }.getOrNull() ?: run {
                failedFiles++
                return@forEach
            }
            directory.walkBottomUp().forEach { entry ->
                if (entry == directory) return@forEach
                val safeEntry = runCatching { entry.canonicalFile }.getOrNull()
                if (safeEntry == null || !CoverCachePolicy.isFileInside(safeEntry, root)) {
                    failedFiles++
                    return@forEach
                }
                if (entry.isFile) {
                    val size = entry.length()
                    if (runCatching { entry.delete() }.getOrDefault(false)) {
                        deletedFiles++
                        freedBytes += size
                    } else {
                        failedFiles++
                    }
                } else if (entry.isDirectory) {
                    // Remove only now-empty cache subdirectories; the two cache roots remain available.
                    val _ = runCatching { entry.delete() }
                }
            }
        }
        return CoverCacheClearResult(deletedFiles, freedBytes, failedFiles)
    }

}
