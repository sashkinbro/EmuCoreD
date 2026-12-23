// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import android.content.Context
import android.net.Uri
import com.sbro.emucored.core.platform.session.ConsoleSessionStorage
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest
import java.util.Locale
import java.util.zip.ZipInputStream
import org.json.JSONObject

/** The user's own files for the Wii U core: disc keys and community graphic packs. Everything here blocks. */
class WiiUUserFiles(context: Context) {
    private val resolver = context.contentResolver
    private val cache = context.cacheDir
    private val root = directory(context)
    private val keys = File(root, "keys.txt")
    private val otp = File(root, "otp.bin")
    private val packs = File(root, "graphicPacks")

    /** [commonKey]: whether the console's own key is there too, in the list or in otp.bin. Discs need it as well. */
    data class KeyStatus(val count: Int, val hasOtp: Boolean, val commonKey: Boolean)

    fun keyStatus(): KeyStatus {
        val listed = if (keys.isFile) keysIn(keys.readText()) else emptySet()
        val otpKey = if (otp.length() == OTP_BYTES) commonKeyOf(otp.readBytes()) else null
        return KeyStatus(listed.size, otpKey != null, otpKey != null || listed.any(::isCommonKey))
    }

    /** Adds the keys of a chosen file to those already there. Returns how many there are now, or null when it has none. */
    fun importKeys(source: Uri): Int? {
        val text = open(source).use { String(it.readNBytesCompat(MAX_KEYS_BYTES), Charsets.UTF_8) }
        val chosen = keysIn(text)
        if (chosen.isEmpty()) return null
        val all = (if (keys.isFile) keysIn(keys.readText()) else emptySet()) + chosen
        check(root.isDirectory || root.mkdirs())
        val next = File(root, "keys.txt.new")
        next.writeText(all.joinToString("\n", postfix = "\n"))
        check(next.renameTo(keys) || (keys.delete() && next.renameTo(keys)))
        return all.size
    }

    /** The memory of the user's own console, which holds its common key. False when it is another file. */
    fun importOtp(source: Uri): Boolean {
        val bytes = open(source).use { it.readNBytesCompat(OTP_BYTES.toInt() + 1) }
        if (commonKeyOf(bytes) == null) return false
        check(root.isDirectory || root.mkdirs())
        otp.writeBytes(bytes)
        return true
    }

    fun removeKeys() {
        keys.delete()
        otp.delete()
    }

    fun packCount(): Int = packs.walkTopDown().count { it.name == "rules.txt" }

    fun importPacks(source: Uri): Int = open(source).use(::installPacks)

    /** The newest packs of the Cemu community, from its own release page. */
    fun downloadPacks(onProgress: (Float) -> Unit): Int {
        val release = connect(RELEASE).let { connection ->
            try { JSONObject(connection.inputStream.bufferedReader().use { it.readText() }) } finally { connection.disconnect() }
        }
        val assets = release.getJSONArray("assets")
        val asset = (0 until assets.length()).map(assets::getJSONObject)
            .firstOrNull { it.getString("name").endsWith(".zip", true) } ?: throw IOException("No archive in the release")
        val archive = File.createTempFile("wiiu-packs", ".zip", cache)
        try {
            val connection = connect(asset.getString("browser_download_url"))
            try {
                val total = connection.contentLengthLong.takeIf { it > 0 } ?: asset.optLong("size", -1)
                var copied = 0L
                connection.inputStream.use { input ->
                    archive.outputStream().use { output ->
                        val buffer = ByteArray(64 * 1024)
                        while (true) {
                            val read = input.read(buffer)
                            if (read < 0) break
                            copied += read
                            if (copied > MAX_PACK_BYTES) throw IOException("The archive is too large")
                            output.write(buffer, 0, read)
                            if (total > 0) onProgress((copied.toFloat() / total).coerceIn(0f, 1f))
                        }
                    }
                }
            } finally { connection.disconnect() }
            return archive.inputStream().use(::installPacks)
        } finally { archive.delete() }
    }

    /** Unpacks beside the old packs and takes their place only when everything is there. */
    private fun installPacks(input: InputStream): Int {
        check(root.isDirectory || root.mkdirs())
        val stage = File(root, "graphicPacks.new")
        val old = File(root, "graphicPacks.old")
        // A swap that was cut short left the previous packs under this name.
        if (!packs.exists() && old.exists()) old.renameTo(packs)
        stage.deleteRecursively()
        old.deleteRecursively()
        try {
            val count = unpack(input, stage)
            if (count == 0) throw IOException("No graphic packs in the archive")
            if (packs.exists() && !packs.renameTo(old)) throw IOException("The old packs are in use")
            if (!stage.renameTo(packs)) {
                old.renameTo(packs)
                throw IOException("The packs could not be put in place")
            }
            return count
        } finally {
            stage.deleteRecursively()
            if (packs.exists()) old.deleteRecursively()
        }
    }

    private fun open(source: Uri): InputStream = resolver.openInputStream(source) ?: throw IOException("Cannot open the file")

    private fun connect(address: String): HttpURLConnection {
        val connection = URL(address).openConnection() as HttpURLConnection
        connection.connectTimeout = 15_000
        connection.readTimeout = 60_000
        connection.setRequestProperty("Accept", "application/json, application/octet-stream, */*")
        connection.setRequestProperty("User-Agent", "Mozilla/5.0 (Android)")
        if (connection.responseCode !in 200..299) {
            val code = connection.responseCode
            connection.disconnect()
            throw IOException("HTTP $code")
        }
        return connection
    }

    companion object {
        private const val RELEASE = "https://api.github.com/repos/cemu-project/cemu_graphic_packs/releases/latest"
        private const val OTP_BYTES = 1024L
        private const val MAX_KEYS_BYTES = 4 * 1024 * 1024
        private const val MAX_PACK_BYTES = 512L * 1024 * 1024
        private const val MAX_PACK_FILES = 60_000
        private val KEY = Regex("[0-9a-fA-F]{32}")
        private const val COMMON_KEY_OFFSET = 0xE0

        /** SHA-256 of the common key, which tells it from the other keys. The app does not hold the key. */
        private const val COMMON_KEY_HASH = "3b4011e584ae694f59f49df13aa5f471a4230ff7c2c7078361b7d624b8eeaa9b"

        private fun isCommonKey(key: ByteArray): Boolean = MessageDigest.getInstance("SHA-256").digest(key)
            .joinToString("") { "%02x".format(Locale.ROOT, it) } == COMMON_KEY_HASH

        private fun isCommonKey(hex: String): Boolean = isCommonKey(hex.chunked(2).map { it.toInt(16).toByte() }.toByteArray())

        internal fun commonKeyOf(otp: ByteArray): ByteArray? {
            if (otp.size.toLong() != OTP_BYTES) return null
            return otp.copyOfRange(COMMON_KEY_OFFSET, COMMON_KEY_OFFSET + 16).takeIf(::isCommonKey)
        }

        fun directory(context: Context): File = File(ConsoleSessionStorage.root(context.filesDir), "wiiu")

        /** One key per line; what follows it, or a line starting with # or ;, is a comment. */
        internal fun keysIn(text: String): Set<String> = text.lineSequence()
            .map { it.trim().removePrefix("\uFEFF") }
            .filterNot { it.startsWith("#") || it.startsWith(";") || it.startsWith("//") }
            .mapNotNull { line -> line.takeWhile { it != '#' && it != ';' }.trim().split(Regex("[\\s=,]+")).firstOrNull(KEY::matches) }
            .map(String::uppercase).toCollection(LinkedHashSet())

        /** Returns the number of packs. Refuses paths that leave [target]. */
        internal fun unpack(input: InputStream, target: File, maxBytes: Long = MAX_PACK_BYTES): Int {
            val base = target.canonicalFile
            check(base.isDirectory || base.mkdirs())
            var files = 0
            var bytes = 0L
            var packs = 0
            ZipInputStream(input.buffered()).use { zip ->
                val buffer = ByteArray(64 * 1024)
                while (true) {
                    val entry = zip.nextEntry ?: break
                    if (++files > MAX_PACK_FILES) throw IOException("Too many files in the archive")
                    val output = File(base, entry.name.replace('\\', '/')).canonicalFile
                    if (output != base && !output.toPath().startsWith(base.toPath())) throw IOException("Invalid path in the archive")
                    if (entry.isDirectory) { output.mkdirs(); continue }
                    output.parentFile?.mkdirs()
                    output.outputStream().use { out ->
                        while (true) {
                            val read = zip.read(buffer)
                            if (read < 0) break
                            bytes += read
                            if (bytes > maxBytes) throw IOException("The archive is too large")
                            out.write(buffer, 0, read)
                        }
                    }
                    if (output.name == "rules.txt") packs++
                }
            }
            return packs
        }

        /** InputStream.readNBytes came with Android 13. */
        private fun InputStream.readNBytesCompat(limit: Int): ByteArray {
            val output = java.io.ByteArrayOutputStream()
            val buffer = ByteArray(16 * 1024)
            while (output.size() < limit) {
                val read = read(buffer, 0, minOf(buffer.size, limit - output.size()))
                if (read < 0) break
                output.write(buffer, 0, read)
            }
            return output.toByteArray()
        }
    }
}
