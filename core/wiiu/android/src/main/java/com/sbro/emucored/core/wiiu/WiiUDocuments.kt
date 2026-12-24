// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import android.content.ContentResolver
import android.net.Uri
import android.provider.DocumentsContract

/**
 * Lets the core read games picked through Android's file chooser. The core puts paths together with "/", so it gets
 * document addresses whose document part has plain slashes instead of "%2F".
 */
internal class WiiUDocuments(private val resolver: ContentResolver) {
    fun open(path: String): Int = attempt(-1) {
        resolver.openFileDescriptor(uri(path), "r")?.use { it.detachFd() } ?: -1
    }

    fun list(path: String): Array<String> = attempt(emptyArray()) {
        val folder = uri(path)
        val children = DocumentsContract.buildChildDocumentsUriUsingTree(folder, DocumentsContract.getDocumentId(folder))
        val found = ArrayList<String>()
        resolver.query(children, arrayOf(DocumentsContract.Document.COLUMN_DOCUMENT_ID), null, null, null)?.use {
            while (it.moveToNext())
                found += toCorePath(DocumentsContract.buildDocumentUriUsingTree(folder, it.getString(0)).toString())
        }
        found.toTypedArray()
    }

    /** 0: nothing there, 1: file, 2: folder. */
    fun kind(path: String): Int = attempt(0) {
        resolver.query(uri(path), arrayOf(DocumentsContract.Document.COLUMN_MIME_TYPE), null, null, null)?.use {
            when {
                !it.moveToFirst() -> 0
                it.getString(0) == DocumentsContract.Document.MIME_TYPE_DIR -> 2
                else -> 1
            }
        } ?: 0
    }

    private fun uri(path: String): Uri = Uri.parse(fromCorePath(path))

    /** Providers throw many kinds of exceptions for a missing document; to the core all of them mean "not there". */
    private inline fun <T> attempt(otherwise: T, action: () -> T): T = try { action() } catch (_: Exception) { otherwise }

    companion object {
        private const val COLON = "%3A"
        private const val SLASH = "%2F"

        /** Leaves ordinary paths alone. */
        fun toCorePath(path: String): String = convert(path, SLASH, "/")
        fun fromCorePath(path: String): String = convert(path, "/", SLASH)

        private fun convert(path: String, from: String, to: String): String {
            if (!path.startsWith("content://")) return path
            val document = path.lastIndexOf(COLON, ignoreCase = true)
            return if (document < 0) path else path.substring(0, document) + path.substring(document).replace(from, to, ignoreCase = true)
        }
    }
}
